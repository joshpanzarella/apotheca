# For you to do

Things only you can do, across Apotheca, the iPhone version and the website. Newest at the bottom of each section.
Claude keeps this list; tick things off by telling Claude, or edit the file.

## Waiting on you now

- [ ] **Publish the GitHub release `build-1257`** (this session was not allowed to). Steps: open
      github.com/joshpanzarella/apotheca/releases/new, tag `build-1257` on commit `83574ee`, title `build-1257`,
      paste the notes Claude sent, attach `dist/firmware/apotheca-rg40xxv.img.gz` and its `.sha256`, tick
      "pre-release", publish. Or ask a new session to do it if you changed the settings.
- [ ] **Build the iPhone app on your Mac** when you are back: `docs/dev/ios.md`. GitHub's Mac already builds it,
      so this should just work. Start with the Simulator (your keyboard drives it), then the 16 Pro with a free
      Apple ID (it stops opening after 7 days; press Run again).
- [ ] **Try the Backbone** when it arrives: every button, the half-press of L2/R2, the four-shoulder panic,
      headphones in the Backbone's jack (and pulled out: does the song stop?).

- [ ] **Delete the stray `preview-check` branch** on github.com/joshpanzarella/shapetaker-site (a copy of the live
      site Claude pushed to test Cloudflare; this session could not delete it).
- [ ] **Turn on branch builds in Cloudflare** for shapetaker-site (Workers, the project's Builds settings), so a branch
      gets a preview link before it goes live. Today every branch build fails, so only `main` can be seen.

## Photos and videos for the website

Drop them into the site repo's `public/apotheca/photos/` named `hero`, `hands`, `card`, `iphone` (.jpg, .webp or
.png) and push: the pages use them on the next build (`src/lib/apotheca-photos.ts` says where each one shows).

Good light, the screen bright (BRIGHTNESS up), no glare. Landscape, and a few square crops' worth of room round
the device. Real songs on screen, not empty ones. Phone or camera both fine; the higher the resolution the better.

- [ ] **The RG40XXV running Apotheca**, front on, on a plain dark surface (the hero picture).
- [ ] The RG40XXV in hands, playing (thumbs on the D-pad and A), from slightly above.
- [ ] Close-ups of the screen: SONG with a full song, the drum grid playing, an instrument page (MORPH or FM-6),
      the FX screen, the automation lane being drawn.
- [ ] A short video (20 to 40 s) of a song being built: a beat, a chord, a scene, play. Screen and hands.
- [ ] The SD card and the box/handheld together (for the "install" part).
- [ ] Later: **the iPhone in the Backbone running Apotheca**, the side panel visible; a finger drawing a lane.
- [ ] Later: a VCV Rack screen with several Shapetaker modules patched (for the home page's module door).

## Decisions open to you (no rush)

- [ ] The Shapetaker ports: which modules, in what order (`docs/plans/shapetaker-ports-plan.md`).
- [ ] The iPhone plan's open calls (`docs/plans/iphone-plan.md`, section 7): which DSP first, more than 12 tracks
      on the phone, App Store or TestFlight only.
- [ ] Guitar recordings for the pedal's chord detector, if you want that prototype.
