-- Both fixture pages use the same module. Each page owns its counter and callback.
local Page = UnLua.Class()

function Page:Construct()
    self.clickCount = self.clickCount or 0
    self.ConfirmAction.onConfirm = function()
        self.clickCount = self.clickCount + 1
        self.StatusText:SetText("Clicks: " .. self.clickCount)
    end
end

function Page:Destruct()
    self.ConfirmAction.onConfirm = nil
end

return Page
