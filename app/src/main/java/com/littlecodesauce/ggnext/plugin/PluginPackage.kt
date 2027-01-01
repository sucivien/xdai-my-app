package com.littlecodesauce.ggnext.plugin

import org.json.JSONObject
import java.io.File
import java.io.InputStream
import java.util.zip.ZipInputStream

data class PluginManifest(
    val id: String,
    val name: String,
    val version: String,
    val author: String,
    val description: String,
    val entry: String,
    val icon: String,
    val hasNative: Boolean,
    val hasRoot: Boolean
)

/** 插件包解析与安装：限制 512 个文件、解压 64 MB，所有路径必须位于包内。 */
object PluginPackage {
    private const val MAX_ENTRIES = 512
    private const val MAX_BYTES = 64L * 1024 * 1024
    private val VALID_ID = Regex("^[a-zA-Z0-9][a-zA-Z0-9._-]{1,63}$")

    fun readManifest(dir: File): PluginManifest {
        val json = JSONObject(File(dir, "manifest.json").readText())
        val id = json.optString("id")
        require(VALID_ID.matches(id)) { "manifest.id: $id" }
        val entry = json.optString("entry", "main.lua")
        require(inside(dir, File(dir, entry)) && File(dir, entry).isFile) { "manifest.entry: $entry" }
        val modules = json.optJSONArray("modules")
        val targets = (0 until (modules?.length() ?: 0)).map { modules?.optJSONObject(it)?.optString("target") }
        val hasRoot = json.optString("rootLib").isNotEmpty() || json.has("rootLibs") ||
            targets.any { it == "root" || it == "both" }
        return PluginManifest(
            id = id,
            name = json.optString("name", id),
            version = json.optString("version", "1.0.0"),
            author = json.optString("author"),
            description = json.optString("description"),
            entry = entry,
            icon = json.optString("icon", "extension"),
            hasNative = targets.isNotEmpty() || (json.optJSONArray("nativeLibs")?.length() ?: 0) > 0,
            hasRoot = hasRoot
        )
    }

    private fun inside(base: File, file: File): Boolean =
        file.canonicalPath.startsWith(base.canonicalPath + File.separator)

    private fun unzip(input: InputStream, dest: File) {
        var entries = 0
        var total = 0L
        val buffer = ByteArray(16384)
        ZipInputStream(input).use { zip ->
            while (true) {
                val entry = zip.nextEntry ?: break
                require(++entries <= MAX_ENTRIES) { "zip entries > $MAX_ENTRIES" }
                val name = entry.name.replace('\\', '/')
                if (name.startsWith("__MACOSX/") || name.endsWith(".DS_Store")) continue
                val out = File(dest, name)
                require(inside(dest, out)) { "zip path: $name" }
                if (entry.isDirectory) {
                    out.mkdirs()
                    continue
                }
                out.parentFile?.mkdirs()
                out.outputStream().use { os ->
                    while (true) {
                        val n = zip.read(buffer)
                        if (n < 0) break
                        total += n
                        require(total <= MAX_BYTES) { "zip size > 64MB" }
                        os.write(buffer, 0, n)
                    }
                }
            }
        }
    }

    /** 安装 `.zip` / `.ggplugin` / 单文件 `.lua`；失败时保留旧版本。 */
    fun install(input: InputStream, fileName: String, root: File): PluginManifest {
        val staging = File(root, ".staging_${System.nanoTime()}").apply { mkdirs() }
        try {
            if (fileName.endsWith(".lua", ignoreCase = true)) {
                val base = fileName.dropLast(4)
                val id = "lua." + base.replace(Regex("[^a-zA-Z0-9._-]"), "_")
                    .ifEmpty { "script" }.take(48) + "." + Integer.toHexString(base.hashCode())
                File(staging, "main.lua").outputStream().use { input.copyTo(it) }
                File(staging, "manifest.json").writeText(JSONObject().put("id", id).put("name", base).toString())
            } else {
                unzip(input, staging)
            }
            val source = if (File(staging, "manifest.json").isFile) staging else {
                staging.listFiles()?.firstOrNull { File(it, "manifest.json").isFile }
                    ?: throw IllegalArgumentException("manifest.json not found")
            }
            val manifest = readManifest(source)
            val dest = File(root, manifest.id)
            val backup = File(root, ".bak_${System.nanoTime()}")
            if (dest.exists()) check(dest.renameTo(backup)) { "cannot replace ${manifest.id}" }
            if (!source.renameTo(dest)) {
                backup.renameTo(dest)
                error("cannot install ${manifest.id}")
            }
            backup.deleteRecursively()
            return manifest
        } finally {
            staging.deleteRecursively()
        }
    }
}
