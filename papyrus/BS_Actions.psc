Scriptname BS_Actions Hidden
{Bonded Steeds - game actions used by the Prisma stable menu (called from BondedSteeds.dll) and by the power.}

Function CallHorse(Actor horse) Global
	Actor player = Game.GetPlayer()
	If !horse
		Return
	EndIf
	Cell here = player.GetParentCell()
	If here && here.IsInterior()
		Debug.Notification("Horses can only be called outside.")
		Return
	EndIf
	If horse.IsDead()
		Debug.Notification(horse.GetDisplayName() + " is dead.")
		Return
	EndIf
	; runde4 11.12.: horses of player-home mods that are not bought there yet stay switched off by the mod's enable
	; marker - Enable() fails on them ("cannot enable an object with an enable state parent"), so they never came
	If horse.IsDisabled() && BondedSteeds.IsHeldByOwnerMod(horse)
		Debug.Notification(horse.GetDisplayName() + " can not come - its home mod keeps it away (not bought there yet?).")
		Return
	EndIf
	Bool sameWorld = horse.GetWorldSpace() == player.GetWorldSpace()
	If horse.Is3DLoaded() && sameWorld && horse.GetDistance(player) < 600.0
		Debug.Notification(horse.GetDisplayName() + " is already here.")
		Return
	EndIf
	Whistle()
	If horse.IsDisabled()
		horse.Enable()  ; a disabled stable horse is still yours - it comes back when called
	EndIf
	Release(horse)
	Game.SetPlayersLastRiddenHorse(horse)
	; like Convenient Horses: a horse that is not loaded or far away is put down out of sight behind the player (away
	; from the camera, ground checked by the DLL) and runs in; a loaded horse close by (< 2500) just runs in
	If !horse.Is3DLoaded() || !sameWorld || horse.GetDistance(player) > 2500.0
		Float[] spot = BondedSteeds.CallSpot()
		If spot.Length == 3
			horse.MoveTo(player, spot[0], spot[1], spot[2])
		Else
			PutBehind(horse, player)
		EndIf
		horse.SetAngle(0.0, 0.0, horse.GetAngleZ() + horse.GetHeadingAngle(player))
	EndIf
	; fix 23.12.: a called horse follows the player afterwards - before, a horse on "Wait here" came running and
	; then walked back to its old spot (its own package took over again)
	SetFollow(horse)
	horse.EvaluatePackage()
	Debug.Notification(horse.GetDisplayName() + " answers your call.")
	RunToPlayer(horse, player)
	BondedSteeds.RefreshStableMenu()
EndFunction

Function PutBehind(Actor horse, Actor player) Global
	Float a = player.GetAngleZ() + 180.0
	horse.MoveTo(player, 300.0 * Math.Sin(a), 300.0 * Math.Cos(a), 0.0)
	horse.SetAngle(0.0, 0.0, player.GetAngleZ())
EndFunction

; the called horse follows (BS_HorseFollowPlayer: it runs in and stops 300-500 units away - 23.12.: no PathToReference
; any more, that ran right into the player). Still far after a few seconds (no path, 3D not ready): it is put 300
; units behind the player - a call never ends with the horse far away.
Function RunToPlayer(Actor horse, Actor player) Global
	Int waited = 0
	While waited < 16 && horse.GetDistance(player) > 1200.0
		Utility.Wait(0.5)
		waited += 1
	EndWhile
	If horse.GetDistance(player) > 1200.0 && !player.IsOnMount()
		Cell here = player.GetParentCell()
		If !here || !here.IsInterior()
			PutBehind(horse, player)
		EndIf
	EndIf
	horse.EvaluatePackage()
EndFunction

; outside a horse may move and be ridden again (Star Unicorns keeps unicorns still in their stalls and blocks riding
; inside the Star Hideout)
Function Release(Actor horse) Global
	horse.SetDontMove(False)
	Cell c = horse.GetParentCell()
	If !c || !c.IsInterior()
		horse.BlockActivation(False)
	EndIf
EndFunction

; "Release from stable" (stable menu / menu page, after a confirmation): the horse leaves the stable and stays a
; normal horse in the world. Saddlebag items go to the player, the saddlebag container is deleted.
Function ReleaseHorse(Actor horse) Global
	If !horse || !BondedSteeds.IsRegistered(horse)
		Return
	EndIf
	Actor player = Game.GetPlayer()
	String n = horse.GetDisplayName()
	ObjectReference bag = BondedSteeds.GetSaddlebag(horse)
	ReferenceAlias f = FollowAlias()
	If f && f.GetActorReference() == horse
		f.Clear()
	EndIf
	BondedSteeds.RemoveHorse(horse)
	Stay(horse, False)
	Protect(horse, False)
	Release(horse)
	horse.EvaluatePackage()
	If bag
		If bag.GetNumItems() > 0
			bag.RemoveAllItems(player, True, True)
			Debug.Notification("The things in " + n + "'s saddlebags are now in your inventory.")
		EndIf
		bag.Disable()
		bag.Delete()
	EndIf
	Debug.Notification(n + " has left your stable.")
	BondedSteeds.RefreshStableMenu()
EndFunction

; Activate held at your horse (BondedSteeds.dll): small vanilla menu
Function HoldMenu(Actor horse) Global
	Message m = Game.GetFormFromFile(0x832, "BondedSteeds.esp") as Message
	If !m || !horse
		Return
	EndIf
	Int choice = m.Show(BondedSteeds.GetLevel(horse) as Float, BondedSteeds.GetFreePoints(horse) as Float)
	If choice == 0
		Follow(horse)
	ElseIf choice == 1
		Wait(horse)
	ElseIf choice == 2
		OpenSaddlebags(horse)
	ElseIf choice == 3
		Feed(horse)
	ElseIf choice == 4
		; Skills...: only the skill points of this horse (Prisma skills menu, Back closes); the big stable menu stays on Call Horse
		If BondedSteeds.IsRegistered(horse) && !BondedSteeds.OpenSkillsMenu(horse)
			Debug.MessageBox(BondedSteeds.GetStatusText(horse) + "\n\nThe skills menu needs Prisma UI or Magelight UI - spend points in the SKSE Menu Framework: Bonded Steeds > Stable.")
		EndIf
	EndIf
EndFunction

; runde4b (11.12., user decision): the ONLY way a horse joins besides "+ Add nearby horse" - Activate held at a horse
; that is not in the stable (or Call Horse on its back): MESG 0x803 "Take into your stable" / "Leave"
Function OfferStable(Actor horse) Global
	Message m = Game.GetFormFromFile(0x803, "BondedSteeds.esp") as Message
	If !m || !horse || horse.IsDead() || BondedSteeds.IsRegistered(horse)
		Return
	EndIf
	If m.Show() == 0
		If BondedSteeds.AddHorse(horse)
			BondedSteeds.RefreshStableMenu()
		Else
			Debug.Notification(horse.GetDisplayName() + " can not join your stable.")
		EndIf
	EndIf
EndFunction

; own call whistle (Sound\FX\BondedSteeds\BS_Whistle.wav, synthesised for this mod)
Function Whistle() Global
	Sound s = Game.GetFormFromFile(0x821, "BondedSteeds.esp") as Sound
	If s
		s.Play(Game.GetPlayer())
	EndIf
EndFunction

Function OpenSaddlebags(Actor horse) Global
	If !horse
		Return
	EndIf
	ObjectReference bag = BondedSteeds.GetSaddlebag(horse)
	If !bag
		Container base = Game.GetFormFromFile(0x804, "BondedSteeds.esp") as Container
		ObjectReference storage = Game.GetFormFromFile(0x806, "BondedSteeds.esp") as ObjectReference
		bag = Game.GetPlayer().PlaceAtMe(base, 1, True)
		bag.MoveTo(storage)
		BondedSteeds.SetSaddlebag(horse, bag)
	EndIf
	bag.Activate(Game.GetPlayer())
EndFunction

ReferenceAlias Function FollowAlias() Global
	Quest q = Game.GetFormFromFile(0x830, "BondedSteeds.esp") as Quest
	If !q
		Return None
	EndIf
	If !q.IsRunning()
		q.Start()
	EndIf
	Return q.GetAlias(0) as ReferenceAlias
EndFunction

Function Follow(Actor horse) Global
	If SetFollow(horse)
		horse.EvaluatePackage()
		Debug.Notification(horse.GetDisplayName() + " follows you.")
	EndIf
	BondedSteeds.RefreshStableMenu()
EndFunction

; puts the horse into the follow alias (one horse follows at a time; the one before now waits where it is)
Bool Function SetFollow(Actor horse) Global
	ReferenceAlias a = FollowAlias()
	If !horse || !a
		Return False
	EndIf
	Actor before = a.GetActorReference()
	Stay(horse, False)
	horse.SetDontMove(False)
	a.ForceRefTo(horse)
	If before && before != horse
		If BondedSteeds.IsRegistered(before)
			Stay(before, True)
		EndIf
		before.EvaluatePackage()
	EndIf
	Return True
EndFunction

Function Wait(Actor horse) Global
	ReferenceAlias a = FollowAlias()
	If horse && a && a.GetActorReference() == horse
		a.Clear()
	EndIf
	If horse
		Stay(horse, True)
		horse.EvaluatePackage()
	EndIf
	If horse
		Debug.Notification(horse.GetDisplayName() + " waits here.")
	EndIf
	BondedSteeds.RefreshStableMenu()
EndFunction

; after fast travel: the horse arrives a moment later behind the player (no whistle, no message)
Function Bring(Actor horse) Global
	Actor player = Game.GetPlayer()
	Cell here = player.GetParentCell()
	If !horse || horse.IsDead() || player.IsOnMount() || (here && here.IsInterior())
		Return
	EndIf
	Float a = player.GetAngleZ() + 180.0
	horse.MoveTo(player, 300.0 * Math.Sin(a), 300.0 * Math.Cos(a), 0.0)
	horse.SetAngle(0.0, 0.0, player.GetAngleZ())
	Release(horse)
	horse.EvaluatePackage()
EndFunction

; waiting (23.12.): a horse of the stable that does not follow sits in one of the 32 aliases of BS_StayQuest (vanilla
; DoNothing package) and stays where you left it - without, its own package walked it back to its old spot
Function Stay(Actor horse, Bool on) Global
	If !horse
		Return
	EndIf
	If on
		ReferenceAlias f = FollowAlias()
		If f && f.GetActorReference() == horse
			Return  ; the following horse never waits
		EndIf
	EndIf
	InAlias(Game.GetFormFromFile(0x834, "BondedSteeds.esp") as Quest, horse, on)
	horse.EvaluatePackage()
EndFunction

; protection: horse in one of the 32 essential aliases of BS_ProtectQuest (on) or out of it (off)
Function Protect(Actor horse, Bool on) Global
	InAlias(Game.GetFormFromFile(0x831, "BondedSteeds.esp") as Quest, horse, on)
EndFunction

; horse into a free alias of one of the 32-alias quests (on) or out of it (off)
Function InAlias(Quest q, Actor horse, Bool on) Global
	If !q || !horse
		Return
	EndIf
	If !q.IsRunning()
		q.Start()
	EndIf
	Int free = -1
	Int i = 0
	While i < 32
		ReferenceAlias a = q.GetAlias(i) as ReferenceAlias
		If a
			ObjectReference r = a.GetReference()
			If r == horse
				If !on
					a.Clear()
				EndIf
				Return
			ElseIf !r && free < 0
				free = i
			EndIf
		EndIf
		i += 1
	EndWhile
	If on && free >= 0
		(q.GetAlias(free) as ReferenceAlias).ForceRefTo(horse)
	EndIf
EndFunction

Function DismountPlayer() Global
	Game.GetPlayer().Dismount()
EndFunction

; 1.0.2: Activate on horseback at a person (BondedSteeds.dll) - talk from the saddle the way Convenient Horses 7.0 does
; it (CHTalkQuestScript): hold the player still, make the person stop and look at the player (its mount too, if it
; rides), wait up to 2 s until it stands, start the conversation with Activate, let the player move during the dialogue
; (camera), then undo everything. Before 1.0.2 the DLL started the conversation right away from the engine while
; everybody was still moving (crash report 24.12.).
Function SaddleTalk(Actor target, Actor targetMount) Global
	Actor player = Game.GetPlayer()
	If !target || target.IsDead() || !player.IsOnMount() || target.IsInCombat() || target.IsInDialogueWithPlayer() || UI.IsMenuOpen("Dialogue Menu")
		Return
	EndIf
	player.SetDontMove(True)
	; slow down to 1 % speed (0 would act as 100); CarryWeight is touched so the engine applies the new speed
	target.SetLookAt(player, True)
	Int targetMod = 1 - target.GetActorValue("SpeedMult") as Int
	target.ModActorValue("SpeedMult", targetMod)
	target.ModActorValue("CarryWeight", 1.0)
	Int mountMod = 0
	If targetMount
		mountMod = 1 - targetMount.GetActorValue("SpeedMult") as Int
		targetMount.ModActorValue("SpeedMult", mountMod)
		targetMount.ModActorValue("CarryWeight", 1.0)
	EndIf
	; wait for the person to come to a halt (2 s timeout)
	Int loop = 10
	While loop && target.GetAnimationVariableFloat("Speed") > 20.0
		loop -= 1
		Utility.Wait(0.2)
	EndWhile
	If !target.IsDead() && !target.IsInCombat() && player.IsOnMount() && target.Activate(player)
		player.SetDontMove(False)
		; the dialogue menu may need a moment to open
		loop = 5
		While loop && !target.IsInDialogueWithPlayer()
			loop -= 1
			Utility.Wait(0.2)
		EndWhile
		While target.IsInDialogueWithPlayer()
			Utility.Wait(0.5)
		EndWhile
	EndIf
	target.ModActorValue("SpeedMult", -targetMod)
	target.ModActorValue("CarryWeight", -1.0)
	If targetMount
		targetMount.ModActorValue("SpeedMult", -mountMod)
		targetMount.ModActorValue("CarryWeight", -1.0)
	EndIf
	target.ClearLookAt()
	player.SetDontMove(False)
EndFunction

; Double-tap Activate on horseback: jump off backwards. Same sequence as Convenient Horses 7.0
; (CHHorseAliasBaseScript.PlayerDismount(true)): start the normal dismount, replace its animation right away with the
; standing jump and let the engine glide the player behind the horse with TranslateTo (450 units/s, 50 units up).
; No own per-frame positioning, the camera is left alone. In water (horse iState 63 = swimming): normal dismount.
Bool Function QuickDismountPlayer(Actor horse) Global
	Actor player = Game.GetPlayer()
	If !horse || !player.IsOnMount()
		Return False
	EndIf
	If horse.GetAnimationVariableInt("iState") == 63
		Return player.Dismount()
	EndIf
	; fast weapon sheathe
	Bool weaponDrawn = player.IsWeaponDrawn()
	If weaponDrawn
		Debug.SendAnimationEvent(player, "MountedSwimStart")
	EndIf
	If !player.Dismount()
		If weaponDrawn
			Debug.SendAnimationEvent(player, "MountedSwimStop")
		EndIf
		Return False
	EndIf
	Int rightHandType = player.GetEquippedItemType(1)
	Bool usingMagic = rightHandType > 7 && rightHandType < 10
	Bool shouldDraw = weaponDrawn || player.IsInCombat()
	; replace the dismount animation with the jump animation
	Debug.SendAnimationEvent(player, "JumpStandingStart")
	If shouldDraw
		If usingMagic
			Debug.SendAnimationEvent(player, "MagicForceEquip")
		Else
			Debug.SendAnimationEvent(player, "WeapOutRightReplaceForceEquip")
		EndIf
	EndIf
	; glide behind the horse
	Float distance = 0.85 * horse.GetLength() * horse.GetScale()
	Float angleZ = horse.GetAngleZ()
	Float x = horse.GetPositionX() - distance * Math.Sin(angleZ)
	Float y = horse.GetPositionY() - distance * Math.Cos(angleZ)
	Float z = horse.GetPositionZ() + 50.0
	Float t0 = Utility.GetCurrentRealTime()
	player.TranslateTo(x, y, z, 0.0, 0.0, 0.0, 450.0)
	If player.IsSprinting()
		Debug.SendAnimationEvent(player, "SprintStop")
	EndIf
	If horse.IsSprinting()
		Debug.SendAnimationEvent(horse, "SprintStop")
	EndIf
	; quicker weapon draw (wait until the weapon is in the hand)
	If shouldDraw && !usingMagic
		Int loop = 50
		While !player.IsWeaponDrawn() && loop
			loop -= 1
		EndWhile
		If loop
			Debug.SendAnimationEvent(player, "WeapEquip_Out")
		EndIf
	EndIf
	; end of the jump; never stay stuck in the jump state
	Utility.Wait(1.36 - (Utility.GetCurrentRealTime() - t0))
	If player.GetAnimationVariableBool("bInJumpState")
		Debug.SendAnimationEvent(player, "JumpLandEnd")
	EndIf
	; 1.0.3 (player report: weapon drawn, stuck on the horse, cannot move): if the engine did not take the player off
	; after all, undo the fast-sheathe state ("MountedSwimStart" above) - CH only undoes it when Dismount() fails at once
	If player.IsOnMount()
		If weaponDrawn
			Debug.SendAnimationEvent(player, "MountedSwimStop")
		EndIf
		Debug.Trace("BS_Actions.QuickDismountPlayer: still mounted after the jump - fast-sheathe state undone, normal dismount")
		Utility.Wait(0.1)
		Return player.Dismount()
	EndIf
	Return True
EndFunction

Function Feed(Actor horse) Global
	If horse
		Debug.Notification(BondedSteeds.FeedHorse(horse))
		BondedSteeds.RefreshStableMenu()
	EndIf
EndFunction
