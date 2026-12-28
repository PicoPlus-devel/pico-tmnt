// The splash screen of the graphical menu
#include "menu_gfx.h"
#if FRENS_GFX_MENU
#include "splash_picture.h"
#include "repo_code.h"

void splashPage(MenuGfx::Splash &page)
{
    static const MenuGfx::Credit credits[] = {
        {"Based on", "MAME, N. Salmoria"},
        {nullptr, "F. Priuli, A. A. Tang"},
        {nullptr, "R. Belmont"},
        {"68000", "Karl Stenerud"},
        {"YM2151", "J. Burczynski, E. Corvi"},
        {"Pico port", "@frenskefrens"},
        {"HDMI driver", "fliperama86"},
        {"NES/WII controllers", "@PaintYourDragon"},
        {nullptr, "@adafruit"},
    };
    page.picture = &splashPicture;
    page.clip = &splashPictureClip;
    page.title = "Pico-TMNT";
    page.subtitle = "TMNT and M.I.A.";
    page.credits = credits;
    page.creditCount = sizeof(credits) / sizeof(credits[0]);
    page.link = "github.com/PicoPlus-devel/pico-tmnt";
    page.repo = &repoCode;
}
#endif
