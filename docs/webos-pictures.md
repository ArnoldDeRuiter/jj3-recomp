# Your own icon and splash screen on an LG TV

The `.ipk` has a plain icon and no splash screen of its own. You can give it both before you install it. Only use pictures you may use, and as with the
rest of the package: keep it to yourself, it is made from the game's code.

## The icon

Replace `cmake/targets/icon.png` with your own picture. It needs:

- a PNG of 130x130 pixels
- one plain colour along the whole edge, or transparent there
- nothing important in the corners

Then set `iconColor` to the colour of that edge, as below. The home screen draws the icon a bit smaller than its rounded tile and fills the rest with
`iconColor`. Without it, or with another colour, you see a square on the tile. (Seen on webOS 10; other versions may draw it differently.)

For pixel art, enlarge it by a whole number without smoothing, for example 32x32 four times. With ImageMagick, on a background of your colour:

    convert small.png -filter point -resize 400% -background '#103050' -gravity center -extent 130x130 cmake/targets/icon.png

## The splash screen

The TV shows it while the game starts. Make a PNG of 1920x1080 pixels and save it as `cmake/targets/splash.png`.
To fill the screen with a picture of another shape, this cuts off what sticks out:

    convert picture.jpg -resize 1920x1080^ -gravity center -extent 1920x1080 cmake/targets/splash.png

## Putting them in the package

In `tools/package.py`, look for `if target == 'webos':`. Add the last line here to `info`, with your own colour:

```python
        info = {'id': app, 'version': VERSION, ...
                'icon': 'icon.png', 'largeIcon': 'icon.png', 'requiredPermissions': [],
                'iconColor': '#103050', 'splashBackground': 'splash.png'}
```

and below the line that copies `icon.png`, one for the splash screen:

```python
        shutil.copy(os.path.join(ROOT, 'cmake', 'targets', 'splash.png'), folder)
```

Leave out `splashBackground` and that second line if you only want an icon.

If you built the game for the TV before, this makes the package again without compiling. Run it in the main folder of this repository:

    python3 tools/package.py webos build-jj3/webos

Install it as usual. The game itself and your saves stay as they are.

## If the TV keeps showing the old icon

The home screen remembers a picture by its file name. Give yours a new one, such as `icon-2.png`: in `cmake/targets/`, in the line that copies it, and twice in `info`. Restarting the TV may help too.
