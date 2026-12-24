#include "menu.h"

extern "C" int jdmenu_overlay_init(const HfApi* api, HfMod* mod);

#if defined(JD_MENU_SMR)
#include "shop/shop.h"
#elif defined(JD_MENU_BALANCE)
#include "unbalance_frontend.h"
#elif defined(JD_MENU_JAMMER)
#include "jammer_frontend.h"
extern "C" int JammerGameplayInit(const HfApi* api, HfMod* mod);
#elif defined(JD_MENU_DEBUG)
#include "debug_frontend.h"
#include "debug_menu.h"
#else
#error Select the mod built with the shared menu.
#endif

extern "C" HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
#if defined(JD_MENU_SMR)
    if (SmrInit(api, mod)) return 1;
    return jdmenu::Initialize(api, mod, "jedsdead.spend-my-resources", "Spend My Resources",
        nullptr, nullptr, jdmenu_overlay_init);
#elif defined(JD_MENU_BALANCE)
    if (UnbalanceMenuInit(api, mod)) return 1;
    return jdmenu::Initialize(api, mod, "jedsdead.unbalance-pass", "JedsDead's UnBalance Pass",
        UnbalanceMenuDraw, UnbalanceMenuOpened, jdmenu_overlay_init);
#elif defined(JD_MENU_DEBUG)
    if (DbgInit(api, mod)) return 1;
    return jdmenu::Initialize(api, mod, "jedsdead.debug-menu", "JedsDead's Debug Menu",
        DebugMenuDraw, DebugMenuOpened, jdmenu_overlay_init);
#else
    if (JammerGameplayInit(api, mod)) return 1;
    return jdmenu::Initialize(api, mod, "jedsdead.jammer-overhaul", "JedsDead's Jammer Overhaul",
        JammerMenuDraw, JammerMenuOpened, jdmenu_overlay_init);
#endif
}
