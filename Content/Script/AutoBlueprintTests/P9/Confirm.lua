-- Runtime UnLua module bound to the shared WBP_Confirm fixture.
local Confirm = UnLua.Class()

function Confirm:Construct()
    self.BTN_Confirm.OnClicked:Add(self, self.handleClick)
end

function Confirm:handleClick()
    if self.onConfirm then
        self.onConfirm()
    end
end

function Confirm:Destruct()
    self.BTN_Confirm.OnClicked:Remove(self, self.handleClick)
end

return Confirm
