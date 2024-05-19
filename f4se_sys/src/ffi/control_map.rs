
use anyhow::anyhow;
use num_derive::FromPrimitive;

use struct_layout::struct_layout;

use crate::address_library::AddressLibrary;
use crate::ffi::player_weapon::BSTArray;

#[derive(Copy, Clone, Eq, PartialEq, Hash, FromPrimitive)]
pub enum InputContextId
{
    MainGameplay = 0,
    BasicMenuNav = 1,
    ThumbNav = 2,
    VirtualController = 3,
    Cursor = 4,
    LThumbCursor = 5,
    Console = 6,
    DebugText = 7,
    Book = 8,
    DebugOverlay = 9,
    TFC = 10,
    DebugMap = 11,
    Lockpick = 12,
    VATS = 13,
    VATSPlayback = 14,
    MultiActivate = 15,
    Workshop = 16,
    Scope = 17,
    SitWait = 18,
    LooksMenu = 19,
    WorkshopAddendum = 20,
    PauseMenu = 21,
    LevelupMenu = 22,
    LevelupMenuPrevNext = 23,
    MainMenu = 24,
    QuickContainerMenu = 25,
    SpecialActivateRollover = 26,
    TwoButtonRollover = 27,
    QuickContainerMenuPerk = 28,
    VertiBird = 29,
    PlayBinkMenu = 30,
    RobotModAddendum = 31,
    CreationClub = 32,
}

#[struct_layout(size = 0x148)]
pub struct ControlMap {
    #[layout(offset = 0x128)]
    pub context_priority_stack: BSTArray<i32>,
}

impl ControlMap {
    pub fn get_singleton(address_library: &AddressLibrary) -> anyhow::Result<*mut *mut ControlMap> {
        let player = address_library
            .get_ptr(325206)
            .map(|ptr| ptr.cast::<*mut ControlMap>())?;
        if player.is_null() {
            return Err(anyhow!("**ControlMap found to be null"));
        }

        Ok(player)
    }
}