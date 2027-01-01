package com.littlecodesauce.ggnext.plugin

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import com.littlecodesauce.ggnext.core.Session
import com.littlecodesauce.ggnext.data.AppLog
import com.littlecodesauce.ggnext.engine.NativeMemBridge
import com.littlecodesauce.ggnext.lua.GgLuaApiHandler
import com.littlecodesauce.ggnext.lua.LuaUiNode
import com.littlecodesauce.ggnext.lua.LuaUiProtocol
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject
import org.json.JSONTokener
import java.io.File
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors

enum class PluginStatus { STOPPED, STARTING, RUNNING, ERROR }

data class PluginSlot(val kind: String, val title: String, val icon: String, val root: LuaUiNode)

data class PluginItem(
    val manifest: PluginManifest,
    val enabled: Boolean,
    val status: PluginStatus = PluginStatus.STOPPED,
    val error: String = "",
    val slots: Map<String, PluginSlot> = emptyMap(),
    val logs: List<String> = emptyList()
)

/** 插件管理：每个插件一个单线程执行器和一个常驻 Lua 虚拟机。 */
object PluginManager {
    private const val TAG = "PluginManager"

    private class Runtime(val executor: ExecutorService) {
        @Volatile var handle = 0L
        @Volatile var stopped = false
        val api = GgLuaApiHandler()
    }

    private val runtimes = ConcurrentHashMap<String, Runtime>()
    private val _items = MutableStateFlow<List<PluginItem>>(emptyList())
    val items = _items.asStateFlow()
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private lateinit var app: Context

    private val root: File get() = File(app.filesDir, "plugins/installed").apply { mkdirs() }
    private fun dataDir(id: String) = File(app.filesDir, "plugins/data/$id").apply { mkdirs() }
    private val disabledFile: File get() = File(app.filesDir, "plugins/disabled.json")

    @Synchronized
    fun init(context: Context) {
        if (::app.isInitialized) return
        app = context.applicationContext
        scope.launch {
            val disabled = readDisabled()
            _items.value = root.listFiles().orEmpty()
                .filter { it.isDirectory && !it.name.startsWith(".") }
                .mapNotNull { dir -> runCatching { PluginPackage.readManifest(dir) }.getOrNull() }
                .map { PluginItem(it, enabled = it.id !in disabled) }
                .sortedBy { it.manifest.name }
            _items.value.filter { it.enabled }.forEach { start(it.manifest.id) }
        }
        scope.launch {
            Session.ui.map { it.target?.packageName }.distinctUntilChanged().collect { pkg ->
                if (pkg != null) emit("process_attached", JSONObject().put("packageName", pkg))
            }
        }
    }

    private fun readDisabled(): Set<String> = runCatching {
        val array = JSONArray(disabledFile.readText())
        (0 until array.length()).map { array.getString(it) }.toSet()
    }.getOrDefault(emptySet())

    private fun change(id: String, block: (PluginItem) -> PluginItem) {
        _items.update { list -> list.map { if (it.manifest.id == id) block(it) else it } }
    }

    private fun log(id: String, message: String) {
        AppLog.i(TAG, "[$id] $message")
        change(id) { it.copy(logs = (it.logs + message).takeLast(100)) }
    }

    fun import(uri: Uri) {
        scope.launch {
            runCatching {
                val name = app.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
                    ?.use { if (it.moveToFirst()) it.getString(0) else null } ?: uri.lastPathSegment.orEmpty()
                val manifest = app.contentResolver.openInputStream(uri)!!.use {
                    PluginPackage.install(it, name, root)
                }
                stop(manifest.id)
                _items.update { list ->
                    (list.filterNot { it.manifest.id == manifest.id } + PluginItem(manifest, enabled = true))
                        .sortedBy { it.manifest.name }
                }
                setEnabled(manifest.id, true)
            }.onFailure {
                AppLog.e(TAG, "import failed", it)
                Session.toast(it.message ?: it.javaClass.simpleName)
            }
        }
    }

    @Synchronized
    fun setEnabled(id: String, enabled: Boolean) {
        val disabled = readDisabled().toMutableSet()
        if (enabled) disabled.remove(id) else disabled.add(id)
        disabledFile.parentFile?.mkdirs()
        disabledFile.writeText(JSONArray(disabled.toList()).toString())
        change(id) { it.copy(enabled = enabled) }
        if (enabled) start(id) else stop(id)
    }

    fun reload(id: String) {
        if (_items.value.any { it.manifest.id == id && it.enabled }) start(id)
    }

    fun delete(id: String) {
        stop(id)
        File(root, id).deleteRecursively()
        dataDir(id).deleteRecursively()
        _items.update { list -> list.filterNot { it.manifest.id == id } }
    }

    @Synchronized
    private fun start(id: String) {
        stop(id)
        val item = _items.value.firstOrNull { it.manifest.id == id } ?: return
        val runtime = Runtime(Executors.newSingleThreadExecutor { Thread(it, "GGNext-Plugin-$id") })
        runtimes[id] = runtime
        change(id) { it.copy(status = PluginStatus.STARTING, error = "", slots = emptyMap(), logs = emptyList()) }
        runtime.executor.execute {
            runCatching {
                check(NativeMemBridge.ensureLoaded(app)) { NativeMemBridge.loadError }
                val dir = File(root, id)
                val props = JSONObject()
                    .put("filesDir", dataDir(id).absolutePath)
                    .put("cacheDir", app.cacheDir.absolutePath)
                    .put("pluginDir", dir.absolutePath)
                runtime.handle = NativeMemBridge.nativeLuaCreate(
                    NativeMemBridge.currentHandle(), PluginCallback(id, runtime), props.toString()
                )
                check(runtime.handle != 0L) { "nativeLuaCreate failed" }
                if (item.manifest.hasNative || item.manifest.hasRoot) {
                    log(id, "warn: manifest native modules are not supported by this host yet")
                }
                val prelude = app.assets.open("plugin_bootstrap.lua").bufferedReader().use { it.readText() }
                val result = JSONObject(
                    NativeMemBridge.nativeLuaOpenPersistent(
                        runtime.handle, File(dir, item.manifest.entry).absolutePath, prelude
                    )
                )
                check(result.optBoolean("ok")) { result.optString("error") }
            }.onSuccess {
                if (!runtime.stopped) change(id) { it.copy(status = PluginStatus.RUNNING) }
            }.onFailure { e ->
                if (!runtime.stopped) {
                    log(id, "error: ${e.message}")
                    change(id) { it.copy(status = PluginStatus.ERROR, error = e.message.orEmpty(), slots = emptyMap()) }
                }
            }
        }
    }

    @Synchronized
    private fun stop(id: String) {
        val runtime = runtimes.remove(id) ?: return
        runtime.stopped = true
        if (runtime.handle != 0L) NativeMemBridge.nativeLuaCancel(runtime.handle)
        runtime.executor.execute {
            val handle = runtime.handle
            if (handle != 0L) {
                NativeMemBridge.nativeLuaPluginDispatch(handle, "unload", "", "null")
                runtime.handle = 0L
                NativeMemBridge.nativeLuaDestroy(handle)
            }
        }
        runtime.executor.shutdown()
        change(id) { it.copy(status = PluginStatus.STOPPED, slots = emptyMap()) }
    }

    private fun post(id: String, kind: String, name: String, payload: Any?) {
        val runtime = runtimes[id] ?: return
        val json = when (payload) {
            null -> "null"
            is String -> JSONObject.quote(payload)
            else -> payload.toString()
        }
        runCatching {
            runtime.executor.execute {
                if (!runtime.stopped && runtime.handle != 0L) {
                    val error = NativeMemBridge.nativeLuaPluginDispatch(runtime.handle, kind, name, json)
                    if (error.isNotEmpty()) log(id, "error: ${String(error, Charsets.UTF_8)}")
                }
            }
        }
    }

    fun dispatchUi(id: String, callbackId: String, payload: Any?) = post(id, "ui", callbackId, payload)

    private fun emit(event: String, payload: Any?) = runtimes.keys.forEach { post(it, "event", event, payload) }

    private fun ok(value: Any?): String = JSONObject().put("ok", true).put("value", value ?: JSONObject.NULL).toString()

    private fun host(id: String, fn: String, args: JSONArray): String = when (fn) {
        "log" -> {
            log(id, "${args.optString(0)}: ${args.optString(1)}")
            ok(true)
        }
        "decode" -> {
            val value = JSONTokener(args.optString(0, "null")).nextValue()
            ok(if (value == JSONObject.NULL) JSONArray() else JSONArray().put(value))
        }
        "kvGet", "kvSet" -> synchronized(this) {
            val file = File(dataDir(id), "kv.json")
            val kv = if (file.isFile) JSONObject(file.readText()) else JSONObject()
            val key = args.getString(0)
            if (fn == "kvGet") {
                ok(if (kv.has(key)) JSONArray().put(kv.get(key)) else JSONArray())
            } else {
                if (args.isNull(1)) kv.remove(key) else kv.put(key, args.get(1))
                val tmp = File(file.path + ".tmp")
                tmp.writeText(kv.toString())
                check(tmp.renameTo(file)) { "kv write failed" }
                ok(true)
            }
        }
        "slot" -> {
            val slot = PluginSlot(args.getString(1), args.getString(2), args.optString(3), LuaUiProtocol.parseNode(args.getJSONObject(4)))
            change(id) { it.copy(slots = it.slots + (args.getString(0) to slot)) }
            ok(true)
        }
        "emit" -> {
            emit(args.getString(0), args.opt(1))
            ok(true)
        }
        else -> JSONObject().put("ok", false).put("raise", true)
            .put("error", "Unsupported plugin host method: plugin.$fn").toString()
    }

    /** 方法签名严格对应 `mem_engine_jni.cpp` 中的 `GetMethodID`。 */
    private class PluginCallback(private val id: String, private val runtime: Runtime) {
        @Suppress("unused")
        fun onHostCall(method: String, argsJson: String): String = try {
            if (method.startsWith("plugin.") && method != "plugin.prepareNative") {
                host(id, method.removePrefix("plugin."), JSONArray(argsJson))
            } else {
                runtime.api.dispatch(method, argsJson)
            }
        } catch (t: Throwable) {
            log(id, "error: $method: ${t.message}")
            JSONObject().put("ok", false).put("raise", false).put("error", t.message).toString()
        }

        @Suppress("unused")
        fun onPrint(line: String) = log(id, line)
    }
}
