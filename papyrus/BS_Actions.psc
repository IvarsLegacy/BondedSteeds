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
	horse.EvaluatePackage()
	Debug.Notification(horse.GetDisplayName() + " answers your call.")
	RunToPlayer(horse, player)
EndFunction

Function PutBehind(Actor horse, Actor player) Global
	Float a = player.GetAngleZ() + 180.0
	horse.MoveTo(player, 300.0 * Math.Sin(a), 300.0 * Math.Cos(a), 0.0)
	horse.SetAngle(0.0, 0.0, player.GetAngleZ())
EndFunction

; the horse runs to the player (PathToReference, run speed). No path (no navmesh, 3D not ready yet): one more try a
; moment later, then it is put 300 units behind the player like before - a call never ends with the horse far away.
Function RunToPlayer(Actor horse, Actor player) Global
	Int tries = 0
	While tries < 2 && horse.GetDistance(player) > 350.0
		If !horse.Is3DLoaded()
			Utility.Wait(0.5)
		EndIf
		If !horse.PathToReference(player, 1.0)
			Utility.Wait(0.5)
		EndIf
		tries += 1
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
		If !BondedSteeds.OpenSkillsMenu(horse)
			Debug.MessageBox(BondedSteeds.GetStatusText(horse) + "\n\nThe skills menu needs Prisma UI - spend points in the SKSE Menu Framework: Bonded Steeds > Stable.")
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
	ReferenceAlias a = FollowAlias()
	If horse && a
		Actor before = a.GetActorReference()
		horse.SetDontMove(False)
		a.ForceRefTo(horse)
		If before && before != horse
			before.EvaluatePackage()
		EndIf
		horse.EvaluatePackage()
		Debug.Notification(horse.GetDisplayName() + " follows you.")
	EndIf
	BondedSteeds.RefreshStableMenu()
EndFunction

Function Wait(Actor horse) Global
	ReferenceAlias a = FollowAlias()
	If horse && a && a.GetActorReference() == horse
		a.Clear()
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

; protection: horse in one of the 32 essential aliases of BS_ProtectQuest (on) or out of it (off)
Function Protect(Actor horse, Bool on) Global
	Quest q = Game.GetFormFromFile(0x831, "BondedSteeds.esp") as Quest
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
	Return True
EndFunction

Function Feed(Actor horse) Global
	If horse
		Debug.Notification(BondedSteeds.FeedHorse(horse))
		BondedSteeds.RefreshStableMenu()
	EndIf
EndFunction
