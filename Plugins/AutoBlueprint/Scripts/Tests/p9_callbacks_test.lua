-- Exercise the bundled runtime modules with two independent UI instances.
UnLua = { Class = function() return {} end }
local folder = "Content/Script/AutoBlueprintTests/P9/"
local confirm = dofile(folder .. "Confirm.lua")
local page = dofile(folder .. "Page.lua")

local function makePage()
    local delegate = {}
    function delegate:Add(owner, fn)
        assert(not self.fn)
        self.owner, self.fn = owner, fn
    end
    function delegate:Remove(owner, fn)
        assert(owner == self.owner and fn == self.fn)
        self.owner, self.fn = nil, nil
    end

    local component = setmetatable({ BTN_Confirm = { OnClicked = delegate } }, { __index = confirm })
    local text = { SetText = function(self, value) self.value = value end }
    local instance = setmetatable({ ConfirmAction = component, StatusText = text }, { __index = page })
    component:Construct()
    instance:Construct()
    return instance, function() delegate.fn(delegate.owner) end
end

local cashier, clickCashier = makePage()
local settlement, clickSettlement = makePage()
clickCashier()
clickCashier()
clickSettlement()
assert(cashier.StatusText.value == "Clicks: 2" and settlement.StatusText.value == "Clicks: 1")
cashier:Destruct()
cashier.ConfirmAction:Destruct()
cashier.ConfirmAction:Construct()
cashier:Construct()
clickCashier()
assert(cashier.StatusText.value == "Clicks: 3" and settlement.StatusText.value == "Clicks: 1")
print("PASS: P9 fixture callback ownership and reattachment (mock delegates)")
