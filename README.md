> **This fork's `pufflimit-gcc6` branch adds a puff limiter to myevic: N puffs per rolling window, a per-hour schedule, and a refusal screen with a countdown. It is experimental, but it boots and the limiter works on real hardware.**
>
> - Tested on a Wismec Predator 228 (W078, HW 1.00): boots, the limiter starts OFF with sane defaults (40 puffs, 2 h window, all hours, fail-closed), the clock seal verifies after setting the time, puffs are counted, and firing is refused at the limit with "Limit Reached" and a countdown. An eVic VTwo Mini (E115, HW 1.00) also boots this branch. Not yet tested: the hours schedule on its own, and behaviour across a battery pull.
> - Configure it from the Limit menu (hold Fire and `+` to open the menus). Set the time first (Clock > Set Date/Time): the limiter only trusts a clock that was set by hand or over USB. Limit > Diag shows whether the clock is trusted.
> - It is self-restraint, not a lock: it can be turned off from its own menu, and stock firmware can always be reflashed.
> - Use this branch, not [`pufflimit`](../../tree/pufflimit). That one is built with a current GCC and did not boot on the E115; this one keeps upstream's `Makefile`, `linker.ld` and `src/myevic.s`, and adds only the limiter source.
> - Build with `./build-gcc6.sh`, which fetches ARM GNU Embedded 6-2017-q2 (GCC 6.3.1), checks its SHA-256, builds into `build/`, and refuses to produce an image too big for the chip. `./build-gcc6.sh --upstream` builds upstream's own source with the same toolchain, for comparison.
> - Back up your DataFlash and check your box code before flashing anything. Stock firmware can be restored by holding `+` while connecting USB.
> - The limiter can only refuse to fire. Power regulation (`src/atomizer.c`) is unchanged. The Flappy Bird game is left out, because with it the image does not fit in ROM.
> - `bin/myevic.bin` is upstream's stock build, not the limiter.

## **myevic**
This is myevic Custom Firmware.

#### Based on:
*Original VTC Mini 3.03 firmware*

#### Main Features:
The look-and-feel of the myevic firmware is more-or-less identical to the original firmware, so you shouldn't be lost.  
Many new features and options are made available through the menu system; I strongly encourage you to fully read the present documentation.


## Documentation Index 
   __1.__ [Usage and compatibility](git_doc_en/usageandcompatibility_en.md)
   
   __2.__ [Behaviour Changes](git_doc_en/behaviourchanges_en.md)
   
   __3.__ [How to build](git_doc_en/howtobuild_en.md)

   __4.__ [Profiles](git_doc_en/profiles_en.md)

   __5.__ [Menus](git_doc_en/menus_en.md)

   5a. [Main Screen](git_doc_en/mainscr_en.md)
     
   5b. [Screen Menu](git_doc_en/screen_en.md)

   5c. [Coil Menu](git_doc_en/coils_en.md)

   5d. [Vaping Menu](git_doc_en/vaping_en.md)

   5e. [Clock Menu](git_doc_en/clock_en.md)

   5f. [Interface Menu](git_doc_en/interface_en.md)
  
   5d. [Expert Menu](git_doc_en/expert_en.md)

-----
### Thanks to:

    * ReservedField
    * Bane
    * TBXin
    * maelstrom2001
    * Daveee10
    * Eugene San
    * MarkyAD
    * bluenazgul
    * Sharky1980
    * gdb
    
    And many others, supporting this project and taking the time to open or help solving issues.
