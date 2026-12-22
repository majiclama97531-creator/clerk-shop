--!strict
-- Clerk Shop: talk to the clerk and get everything the shop sells in one menu.
-- Needs plugins\clerk_shop.asi, which finds the clerk and opens the game's own shop menu.
--
-- Walk up to the clerk and press the button in the prompt. It looks like the
-- shop's own prompts: "ALL CLOTHING" when you are alone; when both characters are
-- in the shop, two lines: Triangle for Jason's clothes, Square for Lucia's.
-- The backslash key opens it from anywhere in the shop, in case the prompt fails.

local Prompt = require("prompt_helpers")

-- Settings you can change while the game runs (save the file and it reloads).
local BACKUP_KEY = "BACKSLASH" -- F5 to F10 belong to the runners themselves

local SAY: { [string]: string } = {
    ["no rack"] = "Clerk Shop: no racks with your clothes in reach. Step closer to the racks and try again.",
    ["not here"] = "Clerk Shop: only clothing and shoe stores have a clerk menu.",
    ["no menu"] = "Clerk Shop: the menu did not open by itself. The nearest rack may now show the whole shop.",
}

local racks = 0
local clerk = "" -- the clerk's handle (16 bytes), "" = nobody
local spot: any = {} -- where the prompt stands, and how the shop sets its own up
local lines: { any } = {} -- { who, text, type, on }, top line first
local shown = "" -- what the prompts on screen were made for
local made: { { id: number, who: number, on: boolean, group: boolean } } = {}
local group = 0 -- the prompt both lines hang on, 0 = none
local shown_for = -1.0 -- seconds until the buttons are written to the log
local hold = 0.0 -- no prompt for this long after a press
local noted: { [string]: boolean } = {}

local function log(words: string)
    vise.log("clerk_shop: " .. words)
end

local function note_once(key: string, words: string)
    if not noted[key] then
        noted[key] = true
        log(words)
    end
end

local function bytes_from(hex: any): string
    if type(hex) ~= "string" or #hex % 2 ~= 0 then
        return ""
    end
    local bytes = {}
    for i = 1, #hex - 1, 2 do
        local n = tonumber(string.sub(hex, i, i + 1), 16)
        if n == nil then
            return ""
        end
        table.insert(bytes, string.char(n))
    end
    return table.concat(bytes)
end

local function try(name: string, sig: string, ...): any
    local ok, answer = pcall(vise.native.call :: any, name, sig, ...)
    if not ok then
        note_once(name, name .. ": " .. tostring(answer))
        return nil
    end
    return answer
end

local function drop_group()
    if group ~= 0 and try("PLAYER::_IS_INTERACTION_GROUP_VALID", "i32->b", group) == true then
        try("PLAYER::_UNREGISTER_INTERACTION_GROUP", "i32->", group)
    end
    group = 0
end

local function drop_prompts()
    for _, m in made do
        if not m.group then
            Prompt.remove(m.id)
        end
    end
    drop_group()
    made, shown, shown_for = {}, "", -1
end

-- The place and order the racks give their lines.
local function finish(id: number, on: boolean)
    try("PLAYER::_SET_PLAYER_ACTION_PROMPT_SLOT_HASH", "i32,i32,u32->", id, 4, 0x4310E805)
    try("PLAYER::_SET_PLAYER_ACTION_PROMPT_ORDER", "i32,i32->", id, 5)
    if not on then -- grey
        try("PLAYER::_HALT_INTERACTION", "i32->", id)
    end
end

-- Two lines on one prompt, made the way a rack both characters can use makes them.
local function show_together(): boolean
    group = try("PLAYER::_REGISTER_INTERACTION_GROUP", "u32,v3,h,v3,b,b,i32,b,b->i32", 0xAF7C55A7, spot.x, spot.y, spot.z,
        string.rep("\0", 16), 0, 0, 0, spot.a, spot.b, spot.c, spot.d, spot.e) or 0
    if group == 0 then
        note_once("group", "the game made no shared prompt")
        return false
    end
    try("PLAYER::_ADD_INTERACTION_GROUP_FLAG", "i32,u32->", group, 0x82F0455F)
    try("PLAYER::_ADD_INTERACTION_GROUP_FLAG", "i32,u32->", group, 0x1F243D4A)
    for _, l in lines do
        local id = try("PLAYER::_ADD_INTERACTION_OPTION", "i32,u32->i32", group, l.type) or 0
        if id == 0 then
            note_once("option", string.format("the game made no line of type %08X", l.type))
            drop_group()
            made = {}
            return false
        end
        local ok, err = Prompt.set_text(id, l.text)
        if not ok then
            note_once("words", tostring(err))
        end
        try("PLAYER::_INCLUDE_INTERACTION", "i32->", id)
        try("PLAYER::_GRANT_INTERACTION", "i32->", id)
        finish(id, l.on)
        table.insert(made, { id = id, who = l.who, on = l.on, group = true })
    end
    return true
end

local function show_alone(l: any)
    local usual = Prompt.DEFINITION
    Prompt.DEFINITION = l.type
    local id, err = Prompt.on(clerk, l.text, 0, 0, 0.35)
    Prompt.DEFINITION = usual
    if id == nil then
        note_once("prompt", "no prompt: " .. tostring(err))
        return
    end
    if err ~= nil then
        note_once("words", tostring(err))
    end
    finish(id, l.on)
    table.insert(made, { id = id, who = l.who, on = l.on, group = false })
end

local function ask(from: string, who: number)
    log(string.format("asked with the %s, for the %s character, %d rack(s) known", from, if who == 1 then "played" else "other", racks))
    hold = 4
    drop_prompts()
    vise.events.emit("clerk_shop.open", { who })
end

vise.events.on("clerk_shop.state", function(state: any)
    if type(state) ~= "table" then
        return
    end
    racks = tonumber(state.racks) or 0
    clerk = bytes_from(state.clerk)
    if #clerk ~= 16 then
        clerk = ""
    end
    spot = state
    lines = {}
    if type(state.lines) == "table" then
        for _, l in state.lines do
            table.insert(lines, { who = l.who, text = bytes_from(l.text), type = l.type, on = l.on == true })
        end
    end
end)

vise.events.on("clerk_shop.result", function(answer: any)
    log("answer: " .. tostring(answer))
    local words = SAY[tostring(answer)]
    if words ~= nil then
        pcall(vise.subtitle.show :: any, words, 6000)
    end
end)

vise.on_tick(function(dt: number)
    if not vise.native.available() then
        return
    end
    hold = math.max(0, hold - dt)
    if hold <= 0 and vise.input.just_pressed(BACKUP_KEY) then
        ask(BACKUP_KEY .. " key", 1)
        return
    end
    if clerk == "" or #lines == 0 or hold > 0 then
        if shown ~= "" then
            drop_prompts()
        end
        return
    end
    for _, m in made do
        if m.on and Prompt.pressed(m.id) then
            ask("clerk", m.who)
            return
        end
    end
    if shown_for > 0 then
        shown_for -= dt
        if shown_for <= 0 then
            for i, m in made do
                log(string.format("line %d: for %d, button %s, ready %s", i, m.who,
                    tostring(try("PLAYER::_GET_LOCAL_PLAYER_INPUT_FOR_INTERACTION", "i32->i32", m.id)),
                    tostring(try("PLAYER::_IS_INTERACTION_READY", "i32->b", m.id))))
            end
        end
    end
    local want = clerk .. string.format("%.3f %.3f %.3f", spot.x, spot.y, spot.z)
    for _, l in lines do
        want ..= "|" .. l.who .. " " .. l.text .. " " .. l.type .. " " .. tostring(l.on)
    end
    if want == shown then
        return
    end
    drop_prompts()
    shown = want
    if #lines < 2 or not show_together() then
        for _, l in lines do
            show_alone(l)
        end
    end
    if not noted["shown" .. #lines] then
        shown_for = 1
    end
    note_once("shown" .. #lines, string.format("%d line(s) shown on the clerk%s", #lines, if group ~= 0 then ", on one prompt" else ""))
end)

-- Editing this file reloads it: take our prompts away first.
if type(vise.on_unload) == "function" then
    pcall(vise.on_unload, function(reason: string)
        if reason ~= "shutdown" then
            drop_prompts()
        end
    end)
end

vise.events.emit("clerk_shop.hello", 1)
log("loaded; talk to a shop clerk, or press " .. BACKUP_KEY .. " inside a shop")
