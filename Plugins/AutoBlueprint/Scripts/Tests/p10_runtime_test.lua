-- Run the sample's edit and row-rebinding logic without loading Slate.
UnLua = {Class = function() return {} end}
local folder = "Content/Script/AutoBlueprintTests/P10/"
local entryModule = dofile(folder .. "Entry.lua")
local views = dofile(folder .. "Views.lua")

local function item(id, label)
    return {Label = label, GetName = function() return id end, IsA = function() return true end}
end

local function text()
    return {SetText = function(self, value) self.value = value end,
            GetText = function(self) return self.value end}
end

local function array()
    return {Add = table.insert, Num = function(self) return #self end, Get = function(self, i) return self[i] end}
end

local function view(items)
    return {
        items = items,
        GetItemAt = function(self, i) return self.items[i + 1] end,
        GetNumItems = function(self) return #self.items end,
        RemoveItem = function(self, old)
            for i, value in ipairs(self.items) do
                if value == old then table.remove(self.items, i) return end
            end
        end,
        BP_SetListItems = function(self, values) self.items = {table.unpack(values)} end,
        RegenerateAllEntries = function(self) self.refreshed = true end,
        ScrollToTop = function(self) self.top = true end,
    }
end

UE = {
    UP10ExampleItem = {},
    TArray = array,
    NewObject = function() return item("new", "") end,
    UUserObjectListEntryLibrary = {GetListItemObject = function(entry) return entry.actual end},
}
local a, b, c = item("a", "A"), item("b", "B"), item("c", "C")
local page = setmetatable({
    Rows = view({a, b, c}), Tiles = view({a, b, c}), Feedback = text(), revision = 0,
}, {__index = views})
page:editRows()
assert(a.Label == "Updated 1" and page.Rows.items[2].Label == "Inserted 1")
for _, v in ipairs({page.Rows, page.Tiles}) do
    assert(v.refreshed and v.top and #v.items == 3 and v.items[3] == c and v.items[2] ~= b)
end
assert(page.Rows.items[2] == page.Tiles.items[2])

local entry = setmetatable({RowLabel = text()}, {__index = entryModule})
entry:OnListItemObjectSet(a)
entry:BP_OnEntryReleased()
assert(entry.RowLabel.value == "")
entry:OnListItemObjectSet(c)
assert(entry.wasReused and entry.RowLabel.value == c.Label)
local active = array()
active:Add(entry)
page.Branches = view({c})
for _, v in ipairs({page.Rows, page.Tiles, page.Branches}) do
    v.GetDisplayedEntryWidgets = function() return active end
end
entry.actual = c
page:checkRows()
assert(page.Feedback.value:match("Rows visible=1 reused=1"))
entry.actual = b
page:checkRows()
assert(page.Feedback.value:match("stale or missing item"))
print("PASS: P10 sample edits, release/rebind and stale-label detection (mock views)")
