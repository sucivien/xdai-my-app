package com.littlecodesauce.ggnext.ui.home

import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.littlecodesauce.ggnext.core.HomeTab
import com.littlecodesauce.ggnext.core.Session
import com.littlecodesauce.ggnext.lua.LocalLuaDispatch
import com.littlecodesauce.ggnext.lua.LuaUiNodeView
import com.littlecodesauce.ggnext.plugin.PluginItem
import com.littlecodesauce.ggnext.plugin.PluginManager
import com.littlecodesauce.ggnext.plugin.PluginStatus
import com.littlecodesauce.ggnext.ui.components.GgBadge
import com.littlecodesauce.ggnext.ui.components.GgSurfaceCard
import com.littlecodesauce.ggnext.ui.components.GgSwitch
import com.littlecodesauce.ggnext.ui.components.RoseButton
import com.littlecodesauce.ggnext.ui.components.fsp
import com.littlecodesauce.ggnext.ui.components.tr
import com.littlecodesauce.ggnext.ui.theme.GgSpacing
import com.littlecodesauce.ggnext.ui.theme.Rose
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

@Composable
internal fun HomeExtensionsTab() {
    val items by PluginManager.items.collectAsState()
    var filter by rememberSaveable { mutableIntStateOf(0) }
    var open by remember { mutableStateOf<Pair<String, String>?>(null) }
    var detail by remember { mutableStateOf<String?>(null) }
    val context = LocalContext.current
    val importer = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        uri?.let { PluginManager.import(it) }
    }
    val exporter = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/zip")) { uri ->
        uri?.let {
            runCatching {
                ZipOutputStream(context.contentResolver.openOutputStream(it)!!).use { zip ->
                    listOf("manifest.json", "main.lua").forEach { name ->
                        zip.putNextEntry(ZipEntry(name))
                        context.assets.open("plugin_template/$name").use { input -> input.copyTo(zip) }
                        zip.closeEntry()
                    }
                }
            }.onFailure { e -> Session.toast(e.message.orEmpty()) }
        }
    }

    val page = open
    if (page != null) {
        BackHandler { open = null }
        PluginPage(items.firstOrNull { it.manifest.id == page.first }, page.second) { open = null }
        return
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .statusBarsPadding()
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(GgSpacing.Sm)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(GgSpacing.Sm)
        ) {
            Text(tr("扩展"), color = Rose.Text, fontSize = fsp(24f), fontWeight = FontWeight.Medium, modifier = Modifier.weight(1f))
            RoseButton(label = tr("文档")) { Session.selectHomeTab(HomeTab.DOCS) }
            RoseButton(label = tr("模板")) { exporter.launch("plugin_template.zip") }
            RoseButton(label = tr("导入"), filled = true) { importer.launch(arrayOf("*/*")) }
        }

        GgSurfaceCard(contentPadding = PaddingValues(12.dp)) {
            Row(Modifier.fillMaxWidth()) {
                // gg.ext 与 MCP 注册尚未实现，如实显示为 0
                listOf(
                    items.size to "已安装",
                    items.count { it.status == PluginStatus.RUNNING } to "运行中",
                    0 to "gg.ext",
                    0 to "MCP"
                ).forEach { (value, label) ->
                    Column(Modifier.weight(1f), horizontalAlignment = Alignment.CenterHorizontally) {
                        Text(value.toString(), color = Rose.Primary, fontSize = fsp(17f), fontWeight = FontWeight.SemiBold)
                        Text(tr(label), color = Rose.TextSecond, fontSize = fsp(12f))
                    }
                }
            }
        }

        Row(horizontalArrangement = Arrangement.spacedBy(GgSpacing.Sm)) {
            listOf("全部", "运行中", "已停用").forEachIndexed { index, label ->
                RoseButton(label = tr(label), filled = filter == index) { filter = index }
            }
        }

        Column(
            modifier = Modifier.weight(1f).verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(GgSpacing.Sm)
        ) {
            val shown = items.filter {
                when (filter) {
                    1 -> it.status == PluginStatus.RUNNING
                    2 -> !it.enabled
                    else -> true
                }
            }
            if (shown.isEmpty()) Text(tr("暂无插件"), color = Rose.TextSecond, fontSize = fsp(13f))
            shown.forEach { item ->
                PluginCard(
                    item = item,
                    expanded = detail == item.manifest.id,
                    onDetail = { detail = if (detail == item.manifest.id) null else item.manifest.id },
                    onOpen = { slot -> open = item.manifest.id to slot }
                )
            }
        }
    }
}

@Composable
private fun PluginCard(item: PluginItem, expanded: Boolean, onDetail: () -> Unit, onOpen: (String) -> Unit) {
    val manifest = item.manifest
    val (status, color) = when (item.status) {
        PluginStatus.RUNNING -> "运行中" to Rose.Green
        PluginStatus.STARTING -> "启动中" to Rose.Orange
        PluginStatus.ERROR -> "错误" to Rose.Red
        PluginStatus.STOPPED -> "已停用" to Rose.TextSecond
    }
    GgSurfaceCard(contentPadding = PaddingValues(14.dp)) {
        Column(verticalArrangement = Arrangement.spacedBy(GgSpacing.Sm)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(manifest.name, color = Rose.Text, fontSize = fsp(15f), fontWeight = FontWeight.SemiBold)
                        Spacer(Modifier.width(8.dp))
                        GgBadge(text = "v${manifest.version}", translate = false)
                    }
                    Text("● ${tr(status)} · ${manifest.author}", color = color, fontSize = fsp(12f))
                }
                GgSwitch(checked = item.enabled, onCheckedChange = { PluginManager.setEnabled(manifest.id, it) })
            }
            if (manifest.description.isNotBlank()) {
                Text(manifest.description, color = Rose.TextSecond, fontSize = fsp(13f))
            }
            Row(horizontalArrangement = Arrangement.spacedBy(GgSpacing.Sm)) {
                val tabs = item.slots.values.count { it.kind == "tab" }
                if (tabs > 0) GgBadge(text = "${tr("界面")} $tabs", translate = false)
                if (manifest.hasNative) GgBadge(text = "Native", translate = false)
                if (manifest.hasRoot) GgBadge(text = "Root", translate = false)
            }
            Row(horizontalArrangement = Arrangement.spacedBy(GgSpacing.Sm)) {
                item.slots.entries.firstOrNull { it.value.kind == "tab" }?.let { entry ->
                    RoseButton(label = tr("打开")) { onOpen(entry.key) }
                }
                item.slots.entries.firstOrNull { it.value.kind == "settings" }?.let { entry ->
                    RoseButton(label = tr("配置")) { onOpen(entry.key) }
                }
                if (item.enabled) RoseButton(label = tr("重载")) { PluginManager.reload(manifest.id) }
                Spacer(Modifier.weight(1f))
                RoseButton(label = tr("详情")) { onDetail() }
            }
            if (expanded) {
                Text("ID: ${manifest.id}", color = Rose.TextSecond, fontSize = fsp(12f))
                if (item.error.isNotBlank()) Text(item.error, color = Rose.Red, fontSize = fsp(12f))
                item.logs.takeLast(20).forEach { Text(it, color = Rose.TextSecond, fontSize = fsp(11f)) }
                RoseButton(label = tr("删除")) { PluginManager.delete(manifest.id) }
            }
        }
    }
}

@Composable
private fun PluginPage(item: PluginItem?, slotKey: String, onBack: () -> Unit) {
    val slot = item?.slots?.get(slotKey)
    Column(
        modifier = Modifier.fillMaxSize().statusBarsPadding().padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(GgSpacing.Sm)
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(GgSpacing.Sm)) {
            RoseButton(label = tr("返回"), onClick = onBack)
            Text(slot?.title.orEmpty(), color = Rose.Text, fontSize = fsp(17f), fontWeight = FontWeight.SemiBold)
        }
        if (item != null && slot != null) {
            CompositionLocalProvider(
                LocalLuaDispatch provides { id, payload -> PluginManager.dispatchUi(item.manifest.id, id, payload) }
            ) {
                Column(Modifier.weight(1f).verticalScroll(rememberScrollState())) {
                    LuaUiNodeView(slot.root)
                }
            }
        }
    }
}
