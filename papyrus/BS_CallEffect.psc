Scriptname BS_CallEffect extends ActiveMagicEffect
{Bonded Steeds - lesser power "Call Horse".
Opens the Prisma stable menu. Without Prisma UI: next to one of your horses the simple horse menu (saddlebags, feed,
status, main horse), anywhere else outside it calls your main horse.}

Message Property HorseMenu Auto
Message Property ImportMenu Auto
Container Property SaddlebagBase Auto
ObjectReference Property StorageMarker Auto

Event OnEffectStart(Actor akTarget, Actor akCaster)
	Actor player = Game.GetPlayer()
	If akCaster != player
		Return
	EndIf
	If player.IsOnMount()
		Actor ridden = Game.GetPlayersLastRiddenHorse()
		If ridden && BondedSteeds.IsRegistered(ridden)
			HorseOptions(ridden)
		ElseIf ridden
			BS_Actions.OfferStable(ridden)  ; runde4b: horses join only by the player's choice
		EndIf
		Return
	EndIf
	; runde4b (11.12.): horses never join on their own - hold Activate at a horse / Call Horse on its back offers
	; "Take into your stable", the stable menu has "+ Add nearby horse"
	; Prisma stable menu (choose a horse, call it, make it main, saddlebags, feed, training) - can be switched off
	; also with an EMPTY stable (fix 10.12.): the menu then shows "+ Add nearby horse" - before, the menu was skipped and
	; the hint at an unowned horse ("use + Add nearby horse") led nowhere
	If BondedSteeds.CallMenuEnabled() && BondedSteeds.OpenStableMenu()
		Return
	EndIf
	Actor near = BondedSteeds.FindNearbyHorse(450.0)
	If near
		HorseOptions(near)
		Return
	EndIf
	CallMain(player)
EndEvent

Function CallMain(Actor player)
	Cell here = player.GetParentCell()
	If here && here.IsInterior()
		Debug.Notification("Horses can only be called outside.")
		Return
	EndIf
	Actor horse = BondedSteeds.GetMainHorse()
	If !horse
		Debug.Notification("You have no horse in your stable yet. Hold Activate at your horse to take it in.")
		Return
	EndIf
	; runde4: same call as the stable menu (far / unloaded horses appear out of sight and run in; horses their home mod
	; keeps switched off get a message instead of silently not coming)
	BS_Actions.CallHorse(horse)
EndFunction

Function HorseOptions(Actor horse)
	Int choice = HorseMenu.Show(BondedSteeds.GetLevel(horse) as Float, BondedSteeds.GetFreePoints(horse) as Float)
	If choice == 0
		OpenSaddlebags(horse)
	ElseIf choice == 1
		Debug.Notification(BondedSteeds.FeedHorse(horse))
	ElseIf choice == 2
		Debug.MessageBox(BondedSteeds.GetStatusText(horse) + "\n\nSpend points: Skills... (this menu, or hold Activate at your horse).")
	ElseIf choice == 3
		BondedSteeds.SetMainHorse(horse)
	ElseIf choice == 4
		; "Skills..." (MESG 0x802, before Leave) - like the hold menu MESG 0x832: only the skill points of this horse
		If BondedSteeds.IsRegistered(horse) && !BondedSteeds.OpenSkillsMenu(horse)
			Debug.MessageBox(BondedSteeds.GetStatusText(horse) + "\n\nThe skills menu needs Prisma UI or Magelight UI - spend points in the SKSE Menu Framework: Bonded Steeds > Stable.")
		EndIf
	EndIf
EndFunction

Function OpenSaddlebags(Actor horse)
	ObjectReference bag = BondedSteeds.GetSaddlebag(horse)
	If !bag
		bag = Game.GetPlayer().PlaceAtMe(SaddlebagBase, 1, True)
		bag.MoveTo(StorageMarker)
		BondedSteeds.SetSaddlebag(horse, bag)
	EndIf
	bag.Activate(Game.GetPlayer())
EndFunction
