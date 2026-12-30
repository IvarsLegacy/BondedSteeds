import json
S = "Bonded Steeds"
A = []
def art(id, title, text, group=None, overview=False, tags=None):
    a = {"id": id}
    if overview: a["is_overview"] = True
    a["category"] = "Gameplay"; a["subject"] = S
    if group: a["group"] = group
    a["title"] = title; a["text"] = text.strip()
    if tags: a["tags"] = tags
    A.append(a)

art("overview", "Your horse, your stable", """
Bonded Steeds turns your horse from something that waits outside the city gate into a real companion. Every horse you take in gets its own place in your stable: it levels up, earns skill points, carries its own saddlebags and comes running when you whistle.

The key idea: nothing happens on its own. No horse joins your stable by itself, and horses that belong to your followers or other people are never touched. You decide which horses are yours.

Here is the short version to get going:
- Walk up to your horse, look at it and hold Activate for about half a second. Choose Take into your stable.
- Use the lesser power Call Horse (Magic menu, Powers) to call it. Put it on a hotkey - you will use it a lot.
- Ride, gallop into enemies and feed your horse to level it up. Spend the skill points in the stable menu.

Already have horses from earlier in your game? Use Call Horse and choose Find my horses - it lists every horse you own that is not in your stable yet.

The topics below explain everything in more detail.
""", overview=True, tags=["horse", "stable", "mount", "steed"])

art("taking-a-horse", "Taking a horse into your stable", """
Any horse you ride can join: bought horses, horses from other mods, horses you found or tamed. There are three ways to take one in:

- Hold Activate at it. Walk up on foot, look at the horse and hold Activate (E on keyboard, A on controller) for half a second. Choose Take into your stable.
- From the stable menu. Stand next to the horse, use Call Horse and pick + Add nearby horse.
- While riding it. If you sit on a horse that is not in your stable yet, Call Horse offers to take it in.

Horses of your followers and of other NPCs can not be added - not the follower's horse, not a horse ridden by someone else. That keeps your followers' gear safe.

There is no limit. Take in as many horses as you like; each keeps its own level, skill points, saddlebags and name.
""", group="Getting started", tags=["add", "take", "join"])

art("find-my-horses", "Find my horses", """
Playing an older save and can't remember where you left all your horses? Use Call Horse and choose Find my horses in the stable menu.

It searches your game for every horse you bought or tamed that is not in your stable yet and lists them with where they are - "near you", or the name of the place. Every horse starts ticked. Choose a horse to untick it (or tick it again), then choose Take ... into the stable at the bottom. Nothing joins until you confirm.

Horses that are far away stay where they are - once they are in your stable, just call them.

One limit: the game only knows horses it has loaded at some point. If a horse you remember is missing from the list, travel near where you left it and search again, or simply hold Activate at it.
""", group="Getting started", tags=["old save", "existing", "search", "owned"])

art("main-horse", "Your main horse", """
The first horse you take in becomes your main horse automatically. The main horse is the one that comes when you call without choosing - for example when the stable menu is switched off.

To change it, open the stable menu (Call Horse), choose a horse and pick Make main horse. If your main horse ever dies, another horse from your stable takes its place.
""", group="Getting started", tags=["main", "favorite"])

art("call-horse", "Calling your horse", """
Call Horse is a free lesser power that you receive the next time you load a save. It only works outside. Use it and you whistle - your horse comes to you, even if you left it far behind.

What happens depends on where you are and how you set it up:
- Normally, Call Horse opens your stable menu. Pick which horse should come, give it orders, rename it or spend skill points.
- If you chose Always call main horse at the bottom of the stable menu, Call Horse skips the menu and your main horse comes straight away. You can switch the menu back on in the settings page.
- While riding one of your horses, Call Horse opens the small horse menu instead: saddlebags, feed, status, make main horse, skills.
""", group="Calling and orders", tags=["whistle", "summon", "power"])

art("follow-wait", "Follow me and Wait here", """
A horse you call follows you at a little distance, like a loyal companion. When you want it to stay somewhere - outside a dungeon, for example - tell it Wait here. Tell it Follow me and it comes along again.

You can give these orders in two places: in the stable menu (choose the horse), or by holding Activate at the horse on foot.

When you fast travel, a horse that is following you comes along.
""", group="Calling and orders", tags=["follow", "wait", "stay", "fast travel"])

art("controls", "Controls", """
Almost everything uses your Activate key - E on the keyboard, A on the controller. If you remapped Activate, your key works.

On foot, looking at your horse:
- Tap: mount.
- Hold (half a second): the small horse menu - Follow me, Wait here, Saddlebags, Feed, Skills..., Cancel.

On foot, looking at a horse that is not yours:
- Hold: Take into your stable.

On foot, looking at nothing:
- Double-tap: mount your horse if it stands close by (quick mount).

On horseback:
- Tap: use what is in front of you - pick plants, take items, open containers, talk to people. With nothing in front of you, a tap dismounts as usual.
- Double-tap: jump off backwards (quick dismount).
- Hold (half a second): normal dismount.
- Sprint into enemies to trample them.
""", group="Controls", tags=["keys", "activate", "mount", "dismount", "controller"])

art("menus", "Using the menus", """
The stable menu and the skill page work with keyboard, mouse and controller:
- Choose: W / S, the arrow keys, the mouse wheel or the D-pad. Holding up or down scrolls.
- Confirm: E, Enter, a mouse click or A.
- Back: Esc, Tab, right click or B.

The stable menu looks best with Prisma UI or Magelight UI installed. Without either of them you get simple message boxes instead.
""", group="Controls", tags=["menu", "stable menu"])

art("levels-skills", "Levels and skill points", """
Your horses grow with you, up to level 50. They earn experience from riding (more at a gallop), from running enemies down and from being fed.

Every level gives one skill point, and every fifth level gives a bonus point. Spend them in the stable menu (choose the horse, then Training), or with Skills... in the small horse menu. Points go into:
- Speed: a little faster with every point.
- Stamina: more stamina for galloping.
- Stamina Regen: stamina comes back faster.
- Health: tougher in a fight.
- Saddlebags: more room in the bags.
- Trample: more damage and force when you run enemies down.
- Courage: less likely to flee from danger - four points and it is fearless.
- Sure-Footed: less fall damage for horse and rider.

Tip: a horse that keeps running away from dragons and bandits wants a few points in Courage.
""", group="Growing your horse", tags=["level", "xp", "training", "skills", "points"])

art("feeding", "Feeding your horse", """
Feeding gives your horse a little experience (limited per day). The best food is Horse Feed, which you can cook at any cooking pot. Apples, carrots, cabbage and wheat work too, just not as well.

To feed, have the food in your inventory and choose Feed - in the small horse menu (hold Activate at your horse) or in the stable menu.
""", group="Growing your horse", tags=["food", "horse feed", "apple", "carrot"])

art("saddlebags", "Saddlebags", """
Every horse carries its own saddlebags, with room for 60 weight to start and more with every point in Saddlebags. Open them from the saddle with Call Horse, or on foot by holding Activate at the horse.

Each horse has its own bags, so remember which horse carries your loot. If you ever release a horse, its saddlebag items go back to your inventory.
""", group="On the road", tags=["bags", "inventory", "carry weight", "storage"])

art("trample", "Trample", """
Gallop into enemies and they get knocked over and take damage. Every point in Trample makes it hit harder.

By default only hostile people and creatures are hit, so you will not run over guards or your followers by accident.
""", group="On the road", tags=["combat", "charge", "gallop"])

art("saddle", "From the saddle", """
You don't have to climb down for every little thing:
- Harvest and loot: look at a plant, an item or a container and tap Activate.
- Talk: look at a person and tap Activate.
- Horse bars: your horse's health and stamina appear on screen while you ride. You can move them and change their size in the settings.
""", group="On the road", tags=["loot", "harvest", "talk", "hud"])

art("protection", "Keeping your horse alive", """
With protection on (it is on by default), horses in your stable are knocked out instead of killed and get back up after a while. If a horse dies anyway, another horse from your stable becomes the main horse.

Tip: tell your horse to Wait here outside caves and dungeons, and give it points in Health and Courage if you like to ride into fights.
""", group="On the road", tags=["death", "essential", "protect"])

art("rename-release", "Renaming and letting a horse go", """
Rename: open the stable menu, choose the horse and pick Rename.

Release: open the stable menu, choose the horse and pick Release from stable, then choose it a second time to confirm. Whatever is in its saddlebags goes to your inventory, and its level and skill points are lost. The horse stays in the world as a normal horse. You can take it in again later, but it starts over at level 1.
""", group="Managing your stable", tags=["rename", "name", "release", "remove"])

art("settings", "Settings", """
With SKSE Menu Framework installed you find the page Bonded Steeds in its menu. Every feature can be switched on or off there: the stable menu on Call Horse, quick mount, quick dismount, the hold menu, looting and talking from the saddle, trample, protection, fast travel with your horse, the horse bars (with position and size), notifications, how fast horses gain experience and the saddlebag weight limit.

The second tab, Stable, shows all your horses, lets you spend skill points and adds the horse next to you.
""", group="Managing your stable", tags=["options", "mcm", "configure"])

art("good-to-know", "Good to know", """
- Bonded Steeds already does what Convenient Horses does - use one or the other, not both.
- Your followers keep their own horses. Bonded Steeds never changes them and works fine next to follower frameworks.
- Starting fresh in an existing save? Your stable starts empty. Use Find my horses to take in the horses you already own.
- Call Horse only works outside.
- You need Prisma UI, Magelight UI or SKSE Menu Framework to spend skill points.
""", group="Managing your stable", tags=["tips", "faq", "convenient horses", "followers"])

pack = {"schema_version": 1, "id": "lenceviox-bondedsteeds", "title": S, "version": "1.0.0",
        "documented_mod_version": "1.0.4", "requires_plugin": "BondedSteeds.esp", "articles": A}
open("lenceviox-bondedsteeds.json", "w", encoding="utf-8", newline="\n").write(json.dumps(pack, ensure_ascii=False, indent=2) + "\n")
