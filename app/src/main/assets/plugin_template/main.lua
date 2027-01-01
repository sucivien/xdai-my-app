-- GGNext 标准插件入口 (Lua 5.5.1)
-- 可直接打包为 .zip / .ggplugin 后在 GGNext「扩展」页导入

local count = tonumber(plugin.kvGet("click_count", 0)) or 0

local function renderUi()
    return ui.col({
        ui.text("欢迎使用 GGNext 插件模板", { bold = true, tone = "primary" }),
        ui.kv("点击次数 (KV 持久化)", tostring(count)),
        ui.row({
            ui.button("计数 +1", function()
                count = count + 1
                plugin.kvSet("click_count", count)
                plugin.updateSlot("tab:main")
                plugin.updateSlot("win:main")
            end, { filled = true, weight = 1 }),
            ui.button("打开悬浮小窗", function()
                plugin.openWindow({
                    id = "main",
                    mode = "floating",
                    title = "示例悬浮窗",
                    width = 280
                }, renderUi)
            end, { weight = 1 })
        })
    })
end

plugin.registerTab({ id = "main", title = "插件主页", icon = "extension" }, renderUi)

plugin.registerApi("demo", {
    hello = function(name)
        return "Hello, " .. tostring(name or "GGNext") .. "!"
    end
}, {
    hello = { signature = "gg.ext.demo.hello(name)", summary = "示例动态扩展 API" }
})

plugin.on("process_attached", function(ev)
    plugin.log("info", "已附加进程: " .. tostring(ev and ev.packageName or ""))
end)

plugin.log("info", "模板插件已启动")
