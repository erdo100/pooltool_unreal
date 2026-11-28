# Playtest guide

For a person trying the packaged game. The game is pooltool's physics and rules with a new
front end made with Unreal Engine. Nobody has yet played it for longer with a mouse and keyboard
in a visible window; your impressions are what is missing. You need Windows with a GPU that does
Direct3D 12, a mouse with a wheel and a keyboard. You need no Python or Unreal installed.

## Start

1. Copy the `Windows` folder of the package anywhere (it holds `PoolToolUE.exe` and `PtRuntime\`).
2. Start `PoolToolUE.exe`.
3. **The first start is slow.** The game starts its own server, and in a new place pooltool
   compiles its code once: a line says "Connecting to the server" for up to two minutes. The next
   starts take a few seconds. If the game closes within the first second or two, start it again
   (a rare graphics start-up crash is known).
4. The main menu opens: New Game, Settings, Quit. Up and Down and Enter choose, or use the mouse.
   `n` starts a new game, Esc quits.

Quit with Esc at the main menu, or from the pause menu.

## Setting up a game

New Game opens the setup page (keys: up and down move, Enter or Space switches, left and right
change a choice, Esc goes back):

- **Game Type**: Eight Ball, Nine Ball, Three Cushion (default), Snooker, Sum to Three.
- **Table**: only tables that fit the game type are offered (pocket games need a table with
  pockets, carom games a table without; snooker needs the snooker table).
- **Enforce Rules**: on, the game applies the rules, scores, calls fouls and ends. Off is free
  play, where you can move and strike any ball.
- **3D Physics**: off by default. On, elevated cue strikes make the ball jump and balls in the
  air bounce back onto the table.
- **Cue Collision**: on, the cue cannot be pointed through a cushion or another ball, which
  limits how low or high it can go. Off, it ignores everything.
- **Player 1, Player 2**: names (an empty field becomes Player 1 or 2; two equal names are refused).
- **Start Game.**

The rack is random, so two games are not alike. The HUD shows whose turn it is, the score, how
many balls are on the table, and a log of what happened in the last shot (fouls, points).
The rules are pooltool's. When the game ends it says who won; press Enter to go back to the
main menu (or Esc for the pause menu).

### The game types

- **Eight ball and nine ball:** the break starts with ball in hand behind the head string. After a
  foul the next player has ball in hand anywhere. Eight ball also asks for a **call shot** before
  each shot after the break.
- **Snooker:** the white is placed in the D at the start and after a foul (ball in hand inside the
  semicircle). A call is asked for when the rules need a colour called.
- **Three cushion:** a carom game on a table without pockets. The cue ball changes with
  the player. There is no ball in hand.
- **Sum to three:** another carom game, with pooltool's rules for it. No ball in hand.

## The keys

The mouse is **captured** while you aim, watch or use the viewer: it is hidden and its movement
turns the view, as in pooltool. Hold **left Alt** to get the cursor back temporarily. In ball in
hand and call shot the cursor is shown, since you point at the table.

Units below: "a window" means moving the mouse across half the window.

### Everywhere in a game

| Key | What |
|---|---|
| Esc | Pause menu (Resume, Settings, Quit to Main Menu, Quit Game). In the pause menu: resume. In the setup and settings pages: back. At the main menu: quit |
| h | Show or hide the key help |
| wheel | Zoom |
| left Alt (hold) | Show the cursor, to click buttons |

The game also pauses by itself when its window loses focus.

### Aiming (your turn)

| Key | What |
|---|---|
| mouse | Turn the cue around the ball (the camera follows), and move the camera up and down |
| j / k (hold) | Turn the cue left or right with the keyboard; add f for fine steps |
| f (hold) + mouse | Aim in fine steps |
| t (hold) + mouse | Change the camera height only |
| b (hold) + mouse | Elevate the cue, 0 to 89.9 degrees. It never goes below the lowest angle the cue can have without touching a cushion or ball (with Cue Collision on), and it catches at that angle |
| e (hold) + mouse | English: where the tip touches the ball (the HUD shows the contact point). Move the mouse right for the right side of the ball, up for the top |
| x (hold) + mouse | Set the power, 0.05 to 7 m/s |
| space | Shoot with the power you set |
| s (hold), then mouse down, then up | Stroke: pull back (down), then push forward (up) fast. The speed of the forward move decides the power. A short jab does nothing; the stroke must take at least about a third of a second |
| left button (hold) + mouse | Zoom |
| v | View mode: the camera leaves the cue and orbits the table (the cue hides). Hold v + mouse: pan |
| a | Back from view mode to aiming |
| 1 (hold), point, release | Save the camera into a slot; the window is split into nine columns, one per slot |
| 2 (hold), point, release | Load the camera of the slot you point at |
| g (hold) | Ball in hand again, when the rules gave it this turn |
| c (hold) | Call the shot again, when the game asks for calls |
| q (hold) | Choose a different ball to strike, when there is a choice |
| p | Watch the last shot again |
| Esc | Pause menu |

Shooting by space uses the power from x. Shooting by stroke uses the speed of your stroke and
leaves the power setting alone.

### Ball in hand

The camera goes to a top view, the allowed area is outlined in white (the area behind the head
string, the D, or the whole table), and the cue ball follows the pointer.

| Key | What |
|---|---|
| mouse | Move the cue ball. A closed blue ring means the spot is free; a broken orange ring with a cross means it is blocked (the ball in the way is marked) |
| left click or Enter | Place the ball. The server decides; if it refuses, the ring stays orange and you keep placing |
| right button (hold) + mouse | Rotate the camera |
| middle button (hold) + mouse | Pan |
| wheel | Zoom |
| Esc | Play the ball where it lies |

Without rules, with several movable balls, you first point at the ball you want to move (two
thin white rings) and click it.

### Call shot and choosing a ball

The top view again. Balls you may call have a thin blue ring; the one under the pointer a thick
orange ring. Click a ball, then click one of the pocket rings. The call is sent and you go on
to aim.

| Key | What |
|---|---|
| left click or Enter | Take the ball, then the pocket |
| Esc | From the pocket choice back to the ball choice; at the ball choice, the pause menu |
| right and middle button, wheel | Camera, as in ball in hand |

Choosing the ball to strike (q, or at the start of a free-play turn) works the same way: click
the ball, no pocket.

### Watching a shot

After you shoot, the cue strikes and the balls run. The game goes on by itself when they stop.

| Key | What |
|---|---|
| mouse | Orbit the camera (after a short moment of not turning) |
| left button (hold) + mouse | Zoom |
| v (hold) + mouse | Pan |
| space | Pause or resume the playback |
| up / down | Double or halve the speed (from 1/8 to 8 times) |
| left / right (hold) | Rewind or fast forward; add f for fine steps |
| r | Replay the shot from the start |
| p | The previous shot, played again |
| n | Skip this shot, or the next shot while watching an earlier one |
| a | End the playback and take the next shot |
| Enter | After the game is over: back to the main menu |
| z | Undo: not available (the help shows it, nothing happens) |
| Esc | Pause menu |

### The `pt.show` viewer

If you are shown shots with `pt.show(..., backend="unreal")`: n and p go to the next and previous
shot, Enter toggles parallel mode (all shots at once), space pauses, the arrow keys, r, f, the
mouse and the wheel as when watching, and Esc closes the viewer. Hold left Alt to click its buttons.

## Cameras

- **Aim camera**: behind the cue ball, looking along the aim; the mouse turns the cue and the
  camera with it. It stays at least 2 degrees above the cue.
- **View camera** (v): orbits the table; pan and zoom; the cue is hidden. `a` returns.
- **Top camera**: used for ball in hand and calls. Rotate, pan and zoom as above.
- **Watch camera**: an orbit while the balls run.
- **Slots**: nine saved cameras, saved with 1 and loaded with 2 as above. Loading one while
  aiming switches to the view camera.
- Above the table lamp the camera sees the table from outside the room; the walls are solid from
  outside.

## Replays

A shot is replayed by asking the server for it again, so the replay is the same shot every time.
While aiming, p replays your last shot; while watching, p goes back one shot at a time and n
forward again, up to the latest. After a replay the balls return to where the game stands.

## Settings

Main menu or pause menu, Settings. Up and down move, left and right change a choice, Enter or Space
switches, the mouse works too. Everything is saved.

- **Graphics:** Quality (Low to Cinematic, default Epic), Frame Rate (default 120), Inactive
  Frame Rate (30), Window Mode (Windowed, Borderless, Fullscreen), Vertical Sync.
- **Scene:** Room, Floor, Table, Environment Shadows, Advanced Shader, Lighting, Physically-Based
  Rendering. Turn parts off to see what each costs.
- **Carom Tables:** **Table Style** (four looks with different rails, aprons and legs) and
  **Cloth Colour** (as the style, blue, green or grey). They apply at once, also under the
  pause menu, and only to carom tables; the pool and snooker tables keep their own cloth.
- **Audio:** Sounds on or off, Master Volume (0 to 100 percent, left and right step 5).
- **HUD:** all elements on or off, and each one: English Indicator, Stroke Jack (cue elevation and
  stroke), Power Gauge, Player Stats, Help, Shot Log, Logo.
- **Reset to Defaults** resets the graphics, scene, audio and HUD settings.

## Sound

Seven synthesised sounds: the cue strike, ball against ball, ball against cushion, pocket drop,
the ball hitting the pocket's bottom, a ball landing on the cloth, and rolling. They follow the
playback, so pause, speed, rewind and scrub change them as well. Nobody has judged them by ear
yet; whether they sound right and whether a break is too busy is a question for you.

## What feedback helps most

The software side has been tested a lot (automatic games of every type, with checks). Your
judgement on the things a test cannot tell:

1. **Aim and stroke.** Does the mouse turn the cue at a speed you like? (There is no sensitivity
   setting yet; the feel depends on your mouse's resolution.) Is a stroke easy to make, and does
   the shot's power match what you did? Are x with the mouse, and space, easier or worse? Does
   English, elevation and the cue's blocking at cushions feel right? Which key should be different?
2. **Cameras.** Is the aim camera at a good height and distance? Is the view, top and watch
   camera what you want, and is saving and loading slots usable without an overlay?
3. **Look.** The light, the cloth, the wood, the balls and their shine, shadows (a flat disc
   under each ball), the room around the table. Anything that looks wrong, flat, too dark, too
   bright, or flickers. Please say which table and which quality setting.
4. **Ball in hand and call shot.** Are the rings readable (blue free, orange blocked, violet
   chosen)? Is it clear what to click next? Does the pocket choice work for you, and Esc?
5. **Flow.** Fouls and messages, the log, the score, game over, pause, replay, speed.
6. **Speed.** Frame rate at your quality setting, and the wait before a shot starts to play (the
   server simulates it first; a 3D game takes longer).
7. **Sound.** As above.
8. **Anything that breaks:** a crash, a hang, a wrong rule, a ball that does something odd.

When something goes wrong, write down what you did and keep two logs:

- the game's own log under `PoolToolUE\Saved\Logs\` next to `PoolToolUE.exe`, and
- the server's log, `%LOCALAPPDATA%\pooltool_unreal\logs\ptserver.log`.

A screenshot helps for anything about looks.

## Known limits

- The first start after an installation takes a minute or two. A start can rarely crash in the
  first frame; start again.
- No undo. The help lists `z`; it does nothing.
- A ball that is pocketed or leaves the table disappears after its last movement; the pocket's
  basket (snooker) and drop are shown, but not the ball lying in it. Bounces off the table are
  silent, and a cushion's loudness uses the ball's full speed.
- No camera-slot overlay, and no gamepad. The mouse sensitivity cannot be changed.
- With Enforce Rules off and several movable balls, each placement ends the turn.
- Pool and snooker cloths are the colours of the models and cannot be changed; only the carom
  cloth has a setting. Turning Table off in the settings hides the whole table.
- The shadow under a ball is a flat disc and ignores the lamp's position.
- In parallel mode of the `pt.show` viewer the inactive shots are not dimmed.
- One player at the screen, one game at a time, no network play. A game is kept only so that
  it can resume after a lost connection to the server; there is no saved-game menu.
- Windows only.
