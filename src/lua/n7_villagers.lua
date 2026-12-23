-- Fable II, disc build. Called once per poll on the world thread.
-- No entity handles, closures, timers or GeneralScriptManager entries survive.
-- The sole global is a numeric progress marker used to suppress repeated idle diagnostics.
local stats = {seen=0, children=0, ordinary=0, quest=0, family=0,
               eligible=0, changed=0, cant=0, invuln=0, attack=0, target=0, noCombat=0, noTarget=0, errors=0}
local function problem(message)
  stats.errors = stats.errors + 1
  if not stats.error then stats.error = string.sub(tostring(message), 1, 76) end
end

-- Only the common population templates actually present in data/Globals/globals.gdb.
-- Compare engine record IDs directly, never convert a 32-bit hash to a Lua float.
local templates = {
  "CreatureVillagerChildFemaleBase",       "CreatureVillagerChildMaleBase",
  "CreatureVillagerChildFemaleBloodstone", "CreatureVillagerChildMaleBloodstone",
  "CreatureVillagerChildFemaleBWSMarket",  "CreatureVillagerChildMaleBWSMarket",
  "CreatureVillagerChildFemaleKnothole",   "CreatureVillagerChildMaleKnothole",
  "CreatureVillagerChildFemaleRavenscar",  "CreatureVillagerChildMaleRavenscar",
  "CreatureVillagerChildFemaleWestcliff",  "CreatureVillagerChildMaleWestcliff",
  "CreatureVillagerGypsyChildFemaleBowerLake", "CreatureVillagerGypsyChildMaleBowerLake"
}
local ids = {}
local function ordinary_record(entity)
  local id = entity:GetRecord():GetID()
  if not id or GDB.RecordExistsInGlobalDatabase(id) ~= true then return false end
  for i = 1, #templates do
    if not ids[i] then
      local known = GDB.GetRecord(templates[i]):GetID()
      assert(known and GDB.RecordExistsInGlobalDatabase(known) == true, "missing template")
      ids[i] = known
    end
    if id == ids[i] then return true end
  end
  return false
end

-- questmanager.lua checks active and suspended threads by GetIDFromEntity.
-- GetEntityScriptsForEntity also looks up pending bindings under the entity name.
local function free_of_quests(e, key)
  local name = e:GetName()
  if type(name) ~= "string" or name == "" then return false end
  name = string.lower(name)
  if string.find(name, "rose", 1, true) or string.find(name, "hero", 1, true)
      or string.find(name, "player", 1, true) or string.find(name, "quest", 1, true)
      or string.find(name, "q%a%d") then return false end
  if QuestManager.EntitiesWithQuestThread[key] ~= nil
      or QuestManager.SuspendedEntityThreads[key] ~= nil
      or ScriptFunction.FindAllAvailableEntities(e) ~= true then return false end
  local scripts = QuestManager.GetEntityScriptsForEntity(e)
  return type(scripts) == "table" and next(scripts) == nil
      and ScriptFunction.IsPerformingAnyInteractiveCutscene(e) == false
      and ScriptFunction.IsPerformingScriptControlledMovement(e) == false
end

local function player_info(player)
  local key = assert(GetIDFromEntity(player), "missing player ID")
  local family = PlayerFamily.IsAvailable(player)
  assert(type(family) == "boolean", "unknown family state")
  return {entity=player, key=key, family=family}
end

local function unrelated(p, e)
  -- A henchman can lack the family component entirely. Never invoke its
  -- relationship methods without a positive component check.
  if not p then return true end
  if not p.family then return Villager.IsChildOf(e, p.entity) == false end
  return PlayerFamily.IsFamilyMember(p.entity, e) == false
      and PlayerFamily.IsParentOf(p.entity, e) == false
end

local function check(e, hero, second)
  stats.seen = stats.seen + 1
  if not e or e:IsAlive() ~= true or e == hero.entity or (second and e == second.entity)
      or Player.IsAvailable(e) ~= false or Villager.IsAvailable(e) ~= true
      or Age.IsAvailable(e) ~= true or Age.GetAgeGroup(e) ~= EAgeGroup.EAGE_GROUP_CHILD then return end
  stats.children = stats.children + 1
  local key = GetIDFromEntity(e)
  if not key or key == hero.key or (second and key == second.key)
      or Villager.GetOccupation(e) ~= EJobType.JOB_CHILD or not ordinary_record(e) then return end
  stats.ordinary = stats.ordinary + 1
  if not free_of_quests(e, key) then
    stats.quest = stats.quest + 1
    return
  end
  if not unrelated(hero, e) or not unrelated(second, e) then
    stats.family = stats.family + 1
    return
  end
  if Health.IsAvailable(e) ~= true then return end
  local cant, invuln = Health.CantDie(e), Health.IsInvulnerable(e)
  assert(type(cant) == "boolean" and type(invuln) == "boolean", "unknown Health flags")
  local attack, target
  if Combat and Combat.IsAvailable and Combat.IsAvailable(e) == true
      and Combat.GetCanBeAttacked and Combat.SetCanBeAttacked then
    attack = Combat.GetCanBeAttacked(e)
  end
  -- All whitelisted templates declare TargetedComponent F3CEAF80. Some builds
  -- have no IsAvailable binding. Respect it when present, then require a bool.
  if Targeted and Targeted.IsTargetable and Targeted.SetAsTargetable
      and (Targeted.IsAvailable == nil or Targeted.IsAvailable(e) == true) then
    target = Targeted.IsTargetable(e)
  end
  if type(attack) ~= "boolean" then stats.noCombat = stats.noCombat + 1 end
  if type(target) ~= "boolean" then stats.noTarget = stats.noTarget + 1 end
  stats.eligible = stats.eligible + 1
  -- Only touch mismatched status flags. Leave HP and all actions alone.
  local updated = false
  local function set_flag(label, getter, setter, wanted)
    setter(e, wanted)
    assert(getter(e) == wanted, label .. " readback failed")
    stats[label] = stats[label] + 1
    if not updated then stats.changed = stats.changed + 1 end
    updated = true
  end
  if cant then set_flag("cant", Health.CantDie, Health.SetCantDie, false) end
  if invuln then set_flag("invuln", Health.IsInvulnerable, Health.SetAsInvulnerable, false) end
  if attack == false then set_flag("attack", Combat.GetCanBeAttacked, Combat.SetCanBeAttacked, true) end
  if target == false then set_flag("target", Targeted.IsTargetable, Targeted.SetAsTargetable, true) end
end

local function poll()
  local lead = GetPlayerHero()
  if not lead or lead:IsAlive() ~= true or Player.IsAvailable(lead) ~= true then return "loading" end
  local hero = player_info(lead)
  local partner = GetPlayerHenchman()
  local second
  if partner ~= nil then
    local alive = partner:IsAlive()
    assert(type(alive) == "boolean", "unknown partner state")
    if alive then second = player_info(partner) end
  end
  assert(QuestManager.HeroEntity and GetIDFromEntity(QuestManager.HeroEntity) == hero.key
      and type(QuestManager.CurrentlyRunningQuests) == "table"
      and type(QuestManager.EntitiesWithQuestThread) == "table"
      and type(QuestManager.SuspendedEntityThreads) == "table", "quest state unavailable")
  assert(EAgeGroup.EAGE_GROUP_CHILD ~= nil and EJobType.JOB_CHILD ~= nil,
         "missing population enums")
  -- qr_communityservice.lua uses this search and component filter. Run the
  -- quest checks ourselves so no Lua callbacks escape into the search.
  local handle = assert(SearchTools.StartNewSearch("creature"), "search unavailable")
  SearchTools.FilterWithEC(handle, Villager.GetECType())
  local found = SearchTools.GetSearchResults(handle)
  assert(type(found) == "table", "invalid search result")
  for _, e in pairs(found) do
    local ok, err = pcall(check, e, hero, second)
    if not ok then problem(err) end
  end
  return "ready"
end

local ok, state = pcall(poll)
if not ok then problem(state) state = "failed" end
local report = "__n7_npc_reported"
local stage = state ~= "ready" and 0 or stats.eligible > 0 and 4 or stats.ordinary > 0 and 3
    or stats.children > 0 and 2 or 1
local previous = rawget(_G, report)
if type(previous) ~= "number" then previous = -1 end
if stats.errors > 0 or stats.changed > 0 or stage > previous then
  pcall(cprint, "[console] [n7-npc] state=" .. state .. " seen=" .. stats.seen
    .. " children=" .. stats.children .. " ordinary=" .. stats.ordinary
    .. " quest=" .. stats.quest .. " family=" .. stats.family
    .. " eligible=" .. stats.eligible .. " changed=" .. stats.changed
    .. " cant=" .. stats.cant .. " invuln=" .. stats.invuln
    .. " attack=" .. stats.attack .. " target=" .. stats.target
    .. " noCombat=" .. stats.noCombat .. " noTarget=" .. stats.noTarget
    .. " errors=" .. stats.errors .. (stats.error and " first=" .. stats.error or ""))
  if stage > previous then rawset(_G, report, stage) end
end
