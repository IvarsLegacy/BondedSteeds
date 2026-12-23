Scriptname BondedSteeds Hidden
{Bonded Steeds - native functions of BondedSteeds.dll (stable register, levels, saddlebags, feeding).}

Bool Function AddHorse(Actor akHorse) Global Native
; runde4b: ignored (no automatic joining) - returns IsRegistered
Bool Function RegisterHorse(Actor akHorse) Global Native
Bool Function RemoveHorse(Actor akHorse) Global Native
Bool Function IsRegistered(Actor akHorse) Global Native
Actor Function GetMainHorse() Global Native
Function SetMainHorse(Actor akHorse) Global Native
Int Function GetHorseCount() Global Native
Actor Function GetHorse(Int aiIndex) Global Native
Actor Function FindNearbyHorse(Float afRadius) Global Native
String Function GetStatusText(Actor akHorse) Global Native
Int Function GetLevel(Actor akHorse) Global Native
Int Function GetFreePoints(Actor akHorse) Global Native
Bool Function SpendPoint(Actor akHorse, Int aiAttribute) Global Native
ObjectReference Function GetSaddlebag(Actor akHorse) Global Native
Function SetSaddlebag(Actor akHorse, ObjectReference akBag) Global Native
Float Function GetSaddlebagCapacity(Actor akHorse) Global Native
String Function FeedHorse(Actor akHorse) Global Native
Bool Function CallMenuEnabled() Global Native
Function AddXP(Actor akHorse, Float afXP) Global Native
Bool Function OpenStableMenu() Global Native
Bool Function OpenStableMenuFor(Actor akHorse) Global Native
; skills-only menu of this stable horse (quick menu "Skills...")
Bool Function OpenSkillsMenu(Actor akHorse) Global Native
Function RefreshStableMenu() Global Native
Bool Function RenameHorse(Actor akHorse, String asName) Global Native
Bool Function IsFollowing(Actor akHorse) Global Native
; runde4: switched off by its home mod (enable parent, e.g. not bought there yet) - can not be called
Bool Function IsHeldByOwnerMod(Actor akHorse) Global Native
; runde4: offset [x, y, z] from the player to a spot out of sight behind the player for a called horse (empty: none)
Float[] Function CallSpot() Global Native
