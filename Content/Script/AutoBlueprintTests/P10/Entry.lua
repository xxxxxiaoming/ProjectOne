local Entry = UnLua.Class()

function Entry:OnListItemObjectSet(item)
    if not item or not item:IsA(UE.UP10ExampleItem) then
        self.RowLabel:SetText("Preview")
        return
    end

    local id = item:GetName()
    if self.lastItemName and self.lastItemName ~= id then
        self.wasReused = true
    end
    self.lastItemName = id
    self.RowLabel:SetText(item.Label)
end

function Entry:BP_OnEntryReleased()
    self.RowLabel:SetText("")
end

return Entry
