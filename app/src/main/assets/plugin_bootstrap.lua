local call = plugin._call
local slots, events, unloaders = {}, {}, {}
local current, seq

local function log(level, msg) call("log", level, tostring(msg)) end
plugin.log = log

function plugin.kvGet(key, default)
    local r = call("kvGet", tostring(key))
    if r[1] == nil then return default end
    return r[1]
end
function plugin.kvSet(key, value) return call("kvSet", tostring(key), value) end
function plugin.apiVersion() return 4 end

-- ui tree ------------------------------------------------------------------
local function cb(fn)
    if type(fn) ~= "function" or not current then return nil end
    seq = seq + 1
    local id = current.id .. "#" .. seq
    current.callbacks[id] = fn
    return id
end

local events_of = { onClick = "onClickId", onChange = "onChangeId", onSelect = "onSelectId" }
local function normalize(node)
    if type(node) ~= "table" then return { type = "text", text = tostring(node) } end
    local out = {}
    for k, v in pairs(node) do
        if events_of[k] then out[events_of[k]] = cb(v)
        elseif k ~= "children" and type(v) ~= "function" then out[k] = v end
    end
    if node.children then
        local keys = {}
        for k, v in pairs(node.children) do
            if math.type(k) == "integer" and type(v) == "table" then keys[#keys + 1] = k end
        end
        table.sort(keys)
        local list = {}
        for i, k in ipairs(keys) do list[i] = normalize(node.children[k]) end
        out.children = list
    end
    return out
end

local function with(node, opts)
    if type(opts) == "table" then
        for k, v in pairs(opts) do node[k] = v end
        if opts.variant == "primary" then node.filled = true end
    end
    return node
end
local function box(kind, a, b)
    local opts, children = nil, a
    if b ~= nil then opts, children = a, b end
    return with({ type = kind, children = children or {} }, opts)
end
ui.column = function(a, b) return box("column", a, b) end
ui.col = ui.column
ui.row = function(a, b) return box("row", a, b) end
ui.scroll = function(a, b) return box("scroll", a, b) end
ui.card = function(title, children, opts)
    if type(title) == "table" then return box("card", title, children) end
    return with({ type = "card", label = title, children = children or {} }, opts)
end
ui.section = ui.card
ui.text = function(text, a, b)
    local n = { type = "text", text = tostring(text) }
    if type(a) == "string" then n.tone = a; return with(n, b) end
    return with(n, a)
end
ui.badge = function(text, tone) return { type = "badge", text = tostring(text), tone = tone } end
ui.code = function(text, opts) return with({ type = "code", text = tostring(text) }, opts) end
ui.button = function(label, fn, opts) return with({ type = "button", label = label, onClick = fn }, opts) end
ui.iconButton = function(icon, fn, opts) return ui.button(icon, fn, opts) end
ui.input = function(label, value, fn, opts)
    return with({ type = "input", label = label, value = tostring(value or ""), onChange = fn }, opts)
end
ui.switch = function(label, checked, fn, opts)
    return with({ type = "switch", label = label, checked = checked and true or false, onChange = fn }, opts)
end
ui.kv = function(k, v, opts)
    return ui.row({ ui.text(k, "dim"), ui.text(tostring(v), opts) })
end
ui.stat = function(label, value, tone)
    return ui.column({ spacing = 2 }, { ui.text(tostring(value), tone), ui.text(label, "dim") })
end
ui.callout = function(text, tone) return ui.card({ ui.text(text, tone) }) end
ui.empty = function(text) return ui.text(text or "", "dim") end
ui.log = function(lines)
    if type(lines) == "table" then lines = table.concat(lines, "\n") end
    return ui.code(lines or "")
end
ui.segmented = function(items, selected, fn)
    local row = {}
    for i, item in ipairs(items) do
        row[i] = ui.button(tostring(item), fn and function() fn(i) end, { filled = i == selected })
    end
    return ui.row({ spacing = 4 }, row)
end
ui.select = function(label, items, selected, fn)
    local list = { ui.text(label, "dim") }
    for i, item in ipairs(items) do
        list[#list + 1] = ui.button(tostring(item), fn and function() fn(i) end, { filled = i == selected })
    end
    return ui.column({ spacing = 4 }, list)
end
ui.vlist = function(items, onClick, opts)
    if type(items) == "function" then items = items() end
    local labels = {}
    for i, item in ipairs(items or {}) do
        labels[i] = type(item) == "table" and tostring(item.title or item.label or item.text or i) or tostring(item)
    end
    return with({ type = "list", items = labels, onSelect = onClick }, opts)
end
ui.slider = function(label, value, min, max, fn, opts)
    return with({ type = "slider", label = label, value = value, min = min, max = max, onChange = fn }, opts)
end
ui.stepper = function(label, value, step, min, max, fn, opts)
    value = tonumber(value) or 0
    local function go(delta)
        return fn and function() fn(math.max(min or value + delta, math.min(max or value + delta, value + delta))) end
    end
    local unit = type(opts) == "table" and opts.unit or ""
    return ui.row({ ui.text(label), ui.button("-", go(-(step or 1))), ui.text(value .. " " .. unit), ui.button("+", go(step or 1)) })
end
ui.fileInput = function(label, value, fn, opts)
    return ui.input(label, value, fn, opts) -- typed path; no file picker yet
end
ui.progress = function(value, label, opts)
    local ratio = tonumber(value) or 0
    if ratio > 1 then ratio = ratio / 100 end
    return with({ type = "text", text = string.format("%s %d%%", label or "", math.floor(ratio * 100)) }, opts)
end
ui.chips = function(items, selected, fn) return ui.segmented(items, selected, fn) end
ui.flow = ui.row
ui.box = ui.column
ui.grid = function(columns, children)
    local rows, line = {}, {}
    for _, child in ipairs(children or {}) do
        line[#line + 1] = child
        if #line == columns then rows[#rows + 1] = ui.row(line); line = {} end
    end
    if #line > 0 then rows[#rows + 1] = ui.row(line) end
    return ui.column(rows)
end
ui.tabs = function(titles, pages, opts)
    opts = opts or {}
    local key = tostring(opts.id or titles[1])
    current.tabs = current.tabs or {}
    local slot = current
    local index = slot.tabs[key] or opts.selectedIndex or 1
    local header = ui.segmented(titles, index, function(i)
        slot.tabs[key] = i
        if opts.onChange then opts.onChange(i) end
        plugin.updateSlot(slot.id)
    end)
    local page = pages[index]
    if type(page) == "function" then page = page() end
    return ui.column({ header, page or ui.text("") })
end
ui.confirm = function()
    plugin.log("warn", "ui.confirm is not supported by this host yet; treated as cancelled")
    return false
end
ui.toast = function(msg) return gg.toast(tostring(msg)) end
ui.copy = function(text) return gg.copyText(tostring(text), false) end

-- slots --------------------------------------------------------------------
local function render(id)
    local slot = slots[id]
    if not slot then return false end
    current, seq = slot, 0
    slot.callbacks = {}
    local ok, tree = pcall(function() return normalize(slot.fn()) end)
    current = nil
    if not ok then
        log("error", tree)
        tree = { type = "text", text = tostring(tree), tone = "danger" }
    end
    slot.tree = tree
    call("slot", slot.id, slot.kind, slot.title, slot.icon, tree)
    return ok
end

local function register(kind, spec, fn)
    local id = kind .. ":" .. tostring(spec.id)
    slots[id] = { id = id, kind = kind, title = tostring(spec.title or spec.id), icon = spec.icon or "", fn = fn, callbacks = {} }
    return render(id)
end
plugin.registerTab = function(spec, fn) return register("tab", spec, fn) end
plugin.registerSettings = function(spec, fn) return register("settings", spec, fn) end
plugin.updateSlot = function(id) return render(id) end
plugin.delayRender = function(id) return render(id) end

local function find(node, id)
    if node.id == id then return node end
    for _, child in ipairs(node.children or {}) do
        local hit = find(child, id)
        if hit then return hit end
    end
end
plugin.patchSlot = function(slotId, nodeId, patch)
    local slot = slots[slotId]
    local node = slot and slot.tree and find(slot.tree, nodeId)
    if not node then return false end
    for k, v in pairs(patch) do
        if type(v) ~= "function" then node[k] = v end
    end
    call("slot", slot.id, slot.kind, slot.title, slot.icon, slot.tree)
    return true
end

-- events -------------------------------------------------------------------
plugin.on = function(name, fn)
    events[name] = events[name] or {}
    table.insert(events[name], fn)
end
plugin.emit = function(name, payload) return call("emit", tostring(name), payload) end
plugin.onUnload = function(fn) unloaders[#unloaders + 1] = fn end

-- Not implemented by this host yet: say so instead of pretending.
for _, name in ipairs({ "registerToolbar", "registerContextMenu", "registerApi", "registerMcpTool", "openWindow" }) do
    plugin[name] = function()
        log("warn", "plugin." .. name .. " is not supported by this host yet")
        return false
    end
end
-- Routed to a loaded ABI v4 App-side native module (plugin._callNative is a C function,
-- not a host bridge round-trip; see LuaEngine::callAppNativeModule).
plugin.callNative = plugin._callNative
for _, name in ipairs({ "callRoot", "frida", "_host", "focusTab", "closeWindow" }) do
    plugin[name] = function()
        return nil, "plugin." .. name .. " is not supported by this host yet"
    end
end

local function run(fn, arg)
    local ok, err = pcall(fn, arg)
    if not ok then log("error", err) end
end

function __ggp_dispatch(kind, name, json)
    local payload = call("decode", json)[1]
    if kind == "ui" then
        local slotId = name:match("^(.*)#%d+$") or ""
        local slot = slots[slotId]
        local fn = slot and slot.callbacks[name]
        if fn then
            run(fn, payload)
            -- GGNext re-renders the owning slot after every interaction, not just on
            -- an explicit plugin.updateSlot() call (scripts rely on this, see builtin plugins).
            if slot then render(slotId) end
        end
    elseif kind == "event" then
        for _, fn in ipairs(events[name] or {}) do run(fn, payload) end
    elseif kind == "unload" then
        for _, fn in ipairs(unloaders) do run(fn) end
    end
end
