local Views = UnLua.Class()

local function makeItem(outer, label)
    local item = UE.NewObject(UE.UP10ExampleItem, outer)
    item.Label = label
    return item
end

local actions = {
    Jump = "jumpRows",
    EditItems = "editRows",
    Expand = "toggleBranches",
    Rebuild = "toggleBadges",
    Inspect = "checkRows",
}

function Views:Construct()
    self.Rows:ClearListItems()
    self.Tiles:ClearListItems()
    self.Branches:ClearListItems()
    self.Badges:Reset(false)
    self.atEnd = false
    self.expanded = false
    self.revision = 0

    for i = 1, 200 do
        local item = makeItem(self, string.format("Row %03d", i))
        self.Rows:AddItem(item)
        self.Tiles:AddItem(item)
    end

    local root = makeItem(self, "Group")
    root.Children:Add(makeItem(root, "Child A"))
    root.Children:Add(makeItem(root, "Child B"))
    root:SupplyTreeChildren(self.Branches)
    self.Branches:AddItem(root)
    self:toggleBadges()

    for button, method in pairs(actions) do
        self[button].OnClicked:Add(self, self[method])
    end
end

function Views:Destruct()
    for button, method in pairs(actions) do
        self[button].OnClicked:Remove(self, self[method])
    end
end

function Views:jumpRows()
    self.atEnd = not self.atEnd
    local index = self.atEnd and self.Rows:GetNumItems() - 1 or 0
    self.Rows:ScrollIndexIntoView(index)
    self.Tiles:ScrollIndexIntoView(index)
end

function Views:editRows()
    self.revision = self.revision + 1
    local first = self.Rows:GetItemAt(0)
    first.Label = "Updated " .. self.revision

    local removed = self.Rows:GetItemAt(1)
    self.Rows:RemoveItem(removed)
    self.Tiles:RemoveItem(removed)

    -- Build a separate array: SetListItems clears the view's previous item source.
    local items = UE.TArray(UE.UObject)
    items:Add(first)
    items:Add(makeItem(self, "Inserted " .. self.revision))
    for i = 1, self.Rows:GetNumItems() - 1 do
        items:Add(self.Rows:GetItemAt(i))
    end
    self.Rows:BP_SetListItems(items)
    self.Tiles:BP_SetListItems(items)
    self.Rows:RegenerateAllEntries()
    self.Tiles:RegenerateAllEntries()
    self.Rows:ScrollToTop()
    self.Tiles:ScrollToTop()
    self.atEnd = false
    self.Feedback:SetText("Updated first item, replaced second item")
end

function Views:toggleBranches()
    self.expanded = not self.expanded
    self.Branches:SetItemExpansion(self.Branches:GetItemAt(0), self.expanded)
end

function Views:toggleBadges()
    if self.Badges:GetNumEntries() > 0 then
        self.Badges:Reset(false)
        return
    end
    for i = 1, 3 do
        local entry = self.Badges:BP_CreateEntry()
        entry.RowLabel:SetText("Badge " .. i)
    end
end

function Views:checkRows()
    local summary = {}
    for _, name in ipairs({"Rows", "Tiles", "Branches"}) do
        local view = self[name]
        local active = view:GetDisplayedEntryWidgets()
        if active:Num() == 0 or (name ~= "Branches" and active:Num() >= view:GetNumItems()) then
            self.Feedback:SetText(name .. ": unexpected visible count " .. active:Num())
            return
        end
        local rebound = 0
        for i = 1, active:Num() do
            local entry = active:Get(i)
            local item = UE.UUserObjectListEntryLibrary.GetListItemObject(entry)
            if not item or entry.RowLabel:GetText() ~= item.Label then
                self.Feedback:SetText(name .. ": stale or missing item at entry " .. i)
                return
            end
            if entry.wasReused then
                rebound = rebound + 1
            end
        end
        table.insert(summary, string.format("%s visible=%d reused=%d", name, active:Num(), rebound))
    end
    self.Feedback:SetText(table.concat(summary, " | "))
end

return Views
