--!strict
-- Clerk Shop: talk to the clerk and get everything the shop sells in one menu.
-- Needs plugins\clerk_shop.asi, which finds the clerk and opens the game's own shop menu.
--
-- Walk up to the clerk and press the button in the prompt. It looks like the
-- shop's own prompts: "ALL CLOTHING" when you are alone; when both characters are
-- in the shop, two lines: Triangle for Jason's clothes, Square for Lucia's.
-- Next to a mod that fills the racks with thousands of clothes (ExtendedShops) the
-- game cannot load the whole store in one menu. Then the clerk first shows a list
-- of the store's sections, the game's own list menu: pick one and its menu opens
-- with everything in it. Close that and you are back in the shop: talk to the clerk
-- again for the list, which then stands on the next section.
-- Where that list cannot be shown, the prompt names one section ("HATS 3/25"),
-- Square or D-pad left / right change it, and after a menu the next one is up.
-- The backslash key opens it from anywhere in the shop, in case the prompt fails.

local Prompt = require("prompt_helpers")
local has_list, ListMenu = pcall(function(): any
    return require("list_menu_helpers")
end)
local can_pick = has_list and type(ListMenu) == "table" -- else the prompt chooses the section

-- Settings you can change while the game runs (save the file and it reloads).
local BACKUP_KEY = "BACKSLASH" -- F5 to F10 belong to the runners themselves
-- After a section's menu is closed: false = back in the shop (talk to the clerk again),
-- true = the list of sections comes back by itself.
local LIST_COMES_BACK = false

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
local shape = "" -- the same without the words
local pages = 0 -- sections to choose from
local made: { { id: number, who: number, on: boolean, group: boolean } } = {}
local group = 0 -- the prompt both lines hang on, 0 = none
local shown_for = -1.0 -- seconds until the buttons are written to the log
local hold = 0.0 -- no prompt for this long after a press
local noted: { [string]: boolean } = {}
-- The sections the clerk offers: [1] the played character's, [2] the other one's.
local sections: { [number]: any } = {}
-- The list on screen: whose, the number of its first row's section, its rows, all sections.
local pick = { on = false, who = 0, first = 0, rows = 0, total = 0 }
local again: { who: number, at: number, left: number }? = nil -- the list comes back after a menu
local was_up, was_down = false, false
local no_shop = 0.0 -- seconds without a shop around while the list is open
local MENU_UP, MENU_DOWN = 0, 0 -- the game's names for the list's buttons, set on the first tick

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
    made, shown, shape, shown_for = {}, "", "", -1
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

local function ask(from: string, who: number, section: number?)
    log(string.format("asked with the %s, for the %s character, %d rack(s) known", from, if who == 1 then "played" else "other", racks))
    hold = 4
    drop_prompts()
    vise.events.emit("clerk_shop.open", if section ~= nil then { who, section } else { who })
end

-- No list here: the plugin puts the section on the prompt again.
local function give_up_list(why: string)
    if can_pick then
        can_pick = false
        log("no list of sections (" .. why .. "); the prompt names one section at a time")
        vise.events.emit("clerk_shop.picker", { 0 })
    end
    pick.on, again = false, nil
end

-- The game's list menu with this store's sections, the highlight on section `at`.
-- A list holds a dozen rows: a long store is spread over even pages, and going on
-- past a page's last row brings the next page.
local function open_list(who: number, at: number): boolean
    local s = sections[who]
    if not can_pick or type(s) ~= "table" or type(s.keys) ~= "table" or type(s.names) ~= "table" or #s.keys < 2 then
        return false
    end
    local total = #s.keys
    at = math.clamp(math.floor(at), 1, total)
    local most = math.clamp(tonumber(ListMenu.MAX_ROWS) or 10, 2, 10) -- it lends our words a dozen labels at most
    local per = math.ceil(total / math.ceil(total / most))
    local first = math.floor((at - 1) / per) * per + 1
    local words: { any }, labels: { any } = {}, {}
    for i = first, math.min(total, first + per - 1) do
        local name = bytes_from(s.names[i])
        table.insert(words, if name ~= "" then name else string.format("Section %d", i))
        table.insert(labels, if name ~= "" and type(s.keys[i]) == "number" then s.keys[i] else string.format("Section %d", i))
    end
    -- our own words on the rows; if this VISE cannot do that, the game's own names for them
    local ok, err = ListMenu.open(words, { highlight = at - first + 1 })
    if not ok then
        note_once("words in the list", "the list with our words: " .. tostring(err))
        ok, err = ListMenu.open(labels, { highlight = at - first + 1 })
    end
    if not ok then
        give_up_list(tostring(err))
        return false
    end
    pick = { on = true, who = who, first = first, rows = #words, total = total }
    was_up, was_down, no_shop = true, true, 0 -- a button held now is no press
    drop_prompts()
    note_once("list " .. who, string.format("the clerk's list is open: %d sections, %d on a page", total, per))
    if not noted["list hint"] then
        noted["list hint"] = true
        pcall(vise.subtitle.show :: any, string.format("%d sections in this store. Up / down for more, then open one.", total), 6000)
    end
    return true
end

local function held(action: number): boolean
    return try("PAD::IS_CONTROL_PRESSED", "i32,u32->b", 0, action) == true
end

-- While the list is on screen: a pick opens that section, back leaves.
local function follow_list(dt: number)
    no_shop = if racks == 0 then no_shop + dt else 0
    if no_shop > 2 then -- the shop is gone (a save was loaded, ...)
        ListMenu.close()
        pick.on = false
        return
    end
    local up, down = held(MENU_UP), held(MENU_DOWN)
    local went_up, went_down = up and not was_up, down and not was_down
    was_up, was_down = up, down
    local before = ListMenu.highlighted()
    local event, row = ListMenu.update()
    if event == "picked" and row ~= nil then
        pick.on = false
        local s = sections[pick.who]
        local key = if type(s) == "table" and type(s.keys) == "table" then s.keys[pick.first + row - 1] else nil
        ask("clerk's list", pick.who, if type(key) == "number" then key else nil)
    elseif event == "back" or not ListMenu.is_open() then
        pick.on = false
        hold = 0.5
        log("the clerk's list was closed")
    elseif pick.rows < pick.total and went_down and before == pick.rows then
        local to = pick.first + pick.rows
        open_list(pick.who, if to > pick.total then 1 else to)
    elseif pick.rows < pick.total and went_up and before == 1 then
        local to = pick.first - 1
        open_list(pick.who, if to < 1 then pick.total else to)
    end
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
    pages = tonumber(state.pages) or 0
    sections = { [1] = state.s1, [2] = state.s2 }
    -- the plugin was not listening yet when this script said it can show a list
    if can_pick and pages > 1 and state.s1 == nil and state.s2 == nil and not noted["said again"] then
        noted["said again"] = true
        vise.events.emit("clerk_shop.picker", { 1 })
    end
    lines = {}
    if type(state.lines) == "table" then
        for _, l in state.lines do
            table.insert(lines, { who = l.who, text = bytes_from(l.text), type = l.type, on = l.on == true })
        end
    end
end)

-- A section's menu was closed: the list again, on the next section.
vise.events.on("clerk_shop.closed", function(closed: any)
    if LIST_COMES_BACK and can_pick and type(closed) == "table" then
        again = { who = tonumber(closed.who) or 1, at = tonumber(closed.at) or 1, left = 3 }
    end
end)

vise.events.on("clerk_shop.result", function(answer: any)
    log("answer: " .. tostring(answer))
    local words = SAY[tostring(answer)]
    if words ~= nil then
        pcall(vise.subtitle.show :: any, words, 6000)
    end
end)

-- Another section: D-pad left / right (not together with R3, other mods use that) or the arrow keys.
-- vise.input does not see every controller (PlayStation pads), so the game's own
-- D-pad actions are read as well: script pad and frontend, left and right.
local GAME_LEFT, GAME_RIGHT = { 0x1AF81D9E, 0xA65EBAB4 }, { 0x82A9B758, 0xDEB34313 }
local MOVE_LR = 0x4D8FB4C1
local was_turning = 0

local function game_says(actions: { number }): boolean
    for _, action in actions do
        if try("PAD::IS_CONTROL_PRESSED", "i32,u32->b", 0, action) == true then
            return true
        end
    end
    return false
end

local function vise_says(key: string, button: string): boolean
    if vise.input.is_down(key) then
        return true
    end
    local ok, down = pcall(vise.input.pad_is_down :: any, button)
    return ok and down == true
end

-- -1 or 1 on the tick the button goes down, whoever sees it first; else 0
local function turned(): number
    local left, right = vise_says("LEFT", "DPAD_LEFT"), vise_says("RIGHT", "DPAD_RIGHT")
    local from = "vise"
    if not left and not right then
        from = "game"
        left, right = game_says(GAME_LEFT), game_says(GAME_RIGHT)
        -- the stick may count as the same action: walking is not choosing
        if (left or right) and math.abs(tonumber(try("PAD::GET_CONTROL_NORMAL", "i32,u32->f32", 0, MOVE_LR)) or 0) > 0.25 then
            left, right = false, false
        end
    end
    local now = if left == right then 0 elseif left then -1 else 1
    local pressed = now ~= 0 and was_turning == 0
    was_turning = now
    if not pressed then
        return 0
    end
    local ok, stick = pcall(vise.input.pad_is_down :: any, "R3")
    if ok and stick == true then
        return 0
    end
    note_once("from " .. from, "the D-pad or arrow keys are read by: " .. from)
    return now
end

-- The same prompts with other words: no need to take them away.
local function reword(): boolean
    if #made == 0 or #made ~= #lines then
        return false
    end
    for i, m in made do
        if not Prompt.set_text(m.id, lines[i].text) then
            return false
        end
    end
    return true
end

vise.on_tick(function(dt: number)
    if not vise.native.available() then
        return
    end
    hold = math.max(0, hold - dt)
    if MENU_UP == 0 then
        MENU_UP, MENU_DOWN = vise.joaat("INPUT_GAME_MENU_UP"), vise.joaat("INPUT_GAME_MENU_DOWN")
    end
    if pick.on then
        follow_list(dt)
        return
    end
    if again ~= nil then
        local a = again
        a.left -= dt
        if a.left <= 0 or not can_pick then
            again = nil
        elseif a.left < 2.7 and clerk ~= "" and sections[a.who] ~= nil then -- the shop's menu is gone and the clerk is there
            again = nil
            if open_list(a.who, a.at) then
                return
            end
        else -- no prompt in between
            if shown ~= "" then
                drop_prompts()
            end
            return
        end
    end
    if hold <= 0 and vise.input.just_pressed(BACKUP_KEY) then
        if not open_list(1, if type(sections[1]) == "table" then tonumber(sections[1].at) or 1 else 1) then
            ask(BACKUP_KEY .. " key", 1)
        end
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
            if m.who == 3 then -- the second button: the next section
                note_once("next", "sections are changed with the second button")
                hold = 0.1 -- a pressed prompt is used up: a new one
                drop_prompts()
                vise.events.emit("clerk_shop.turn", { 1 })
                return
            end
            local s = sections[m.who]
            if not open_list(m.who, if type(s) == "table" then tonumber(s.at) or 1 else 1) then
                ask("clerk", m.who)
            end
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
    if pages > 1 and #made > 0 and not can_pick then
        note_once("pad", "sections can be changed; controller: " .. tostring(select(2, pcall(vise.input.pad_type :: any))))
        if not noted["hint" .. clerk] then
            noted["hint" .. clerk] = true
            pcall(vise.subtitle.show :: any, if #lines > 1 and lines[2].who == 3 then "Square: next section. D-pad left / right works too." else "D-pad left / right: change the section", 5000)
        end
        local by = turned()
        if by ~= 0 then
            vise.events.emit("clerk_shop.turn", { by })
        end
    end
    local place = clerk .. string.format("%.3f %.3f %.3f", spot.x, spot.y, spot.z)
    local want = ""
    for _, l in lines do
        place ..= "|" .. l.who .. " " .. l.type .. " " .. tostring(l.on)
        want ..= "|" .. l.text
    end
    want = place .. want
    if want == shown then
        return
    end
    if place == shape and reword() then
        shown = want
        return
    end
    drop_prompts()
    shown, shape = want, place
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

if can_pick then
    vise.events.emit("clerk_shop.picker", { 1 })
else
    log("no list menu in this VISE; the prompt names one section at a time")
end
vise.events.emit("clerk_shop.hello", 1)
log("loaded; talk to a shop clerk, or press " .. BACKUP_KEY .. " inside a shop")
