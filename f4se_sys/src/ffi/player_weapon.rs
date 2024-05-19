use std::ffi::CStr;
use std::ptr::addr_of_mut;
use std::sync::atomic::AtomicU32;
use std::sync::OnceLock;

use anyhow::anyhow;

use struct_layout::struct_layout;

use crate::address_library::AddressLibrary;
use crate::ffi::SendMutPtr;
use crate::ffi::tes_camera::{NiAVObject, NiNode};

#[repr(C)]
pub struct BSSimpleListNode<T> {
    pub value: T,
    pub next: *mut BSSimpleListNode<T>,
}

impl<T> BSSimpleListNode<T> {
    pub fn collect(this: *mut BSSimpleListNode<T>) -> Vec<T> where T: Copy {
        let mut result = Vec::new();

        let mut ptr = this;
        while !ptr.is_null() {
            result.push(unsafe { (*ptr).value });
            ptr = unsafe { (*ptr).next };
        }

        result
    }
}

#[struct_layout(size = 0x28)]
pub struct BGSKeyword {
    #[layout(offset = 0x00)]
    pub form: TESForm,
    #[layout(offset = 0x20)]
    pub editor_id: BSFixedString,
}

#[struct_layout(size = 0x20)]
pub struct BGSKeywordForm {
    #[layout(offset = 0x10)]
    pub keywords: *mut *mut BGSKeyword,
    #[layout(offset = 0x18)]
    pub num_keywords: u32,
}

#[struct_layout(size = 0x4)]
pub struct BSIntrusiveRefCounted {
    #[layout(offset = 0x0)]
    pub ref_count: AtomicU32, // Apparently uses SqtCast ?
}

#[derive(Copy, Clone)]
#[struct_layout(size = 0x4)]
pub struct BSTDataBufferBlock {
    #[layout(offset = 0x0)]
    _bit_field: u32,
}

impl BSTDataBufferBlock {
    pub fn get_size(self) -> u32 {
        self._bit_field & 0xFFFFFF
    }

    pub fn get_id(self) -> u8 {
        (self._bit_field >> 24) as u8
    }
}

#[derive(Copy, Clone)]
pub struct BSTDataBuffer<const N: usize> {
    pub buffer: *mut u8,
    pub size: u32,
}

impl<const N: usize> BSTDataBuffer<N> {
    pub fn get_block(&self, id: u8) -> (*mut BSTDataBufferBlock, u32) {
        if self.buffer.is_null() {
            return (std::ptr::null_mut(), 0);
        }

        let mut offset = 0;
        let blocks = unsafe { self.buffer.offset(self.size as isize).cast::<BSTDataBufferBlock>() };

        for i in 0..N {
            let block_ptr = unsafe { blocks.offset(i as isize) };
            let block = unsafe { *block_ptr };
            if block.get_id() == 0xFF {
                break;
            }

            if block.get_id() == id {
                return (block_ptr, offset);
            }

            offset += block.get_size();
        }

        (std::ptr::null_mut(), 0)
    }

    pub fn get_buffer<T>(&self, id: u8) -> *mut [T] {
        let (block, offset) = self.get_block(id);
        if !block.is_null() {
            unsafe {
                std::slice::from_raw_parts_mut(
                    self.buffer.offset(offset as isize).cast::<T>(),
                    (*block).get_size() as usize / std::mem::size_of::<T>(),
                )
            }
        } else {
            &mut [][..] as *mut _
        }
    }
}

#[struct_layout(size = 0x18)]
pub struct BSExtraData {
    #[layout(offset = 0x08)]
    pub next: *mut BSExtraData,
    #[layout(offset = 0x10)]
    pub flags: u16,
    #[layout(offset = 0x12)]
    pub ty: u8,
}

impl BSExtraData {
    pub const EXTRA_DATA_TYPE_NONE: u8 = 0;
    // BSExtraData
    pub const EXTRA_DATA_TYPE_OBJECT_INSTANCE: u8 = 53; // BGSObjectInstanceExtra
}

#[struct_layout(size = 0x18)]
pub struct BSStringPoolEntry {
    #[layout(offset = 0x00)]
    left: *mut BSStringPoolEntry,
    #[layout(offset = 0x08)]
    flags: u16,
    #[layout(offset = 0x10)]
    right_or_length: *mut BSStringPoolEntry,
}

impl BSStringPoolEntry {
    const K_SHALLOW: u16 = 1 << 14;
    #[allow(dead_code)]
    const K_WIDE: u16 = 1 << 15;
    #[allow(dead_code)]
    const K_REF_COUNT_MASK: u16 = 0x3FFF;

    pub fn get_data(this: *mut BSStringPoolEntry) -> *const std::ffi::c_char {
        let entry = Self::leaf(this);
        if !entry.is_null() {
            unsafe { entry.offset(1) as *const _ as *const std::ffi::c_char }
        } else {
            std::ptr::null()
        }
    }

    pub fn leaf(this: *mut BSStringPoolEntry) -> *mut BSStringPoolEntry {
        let mut iter = this;
        while !iter.is_null() && Self::is_shallow(unsafe { (*iter).flags }) {
            iter = unsafe { (*iter).right_or_length };
        }
        iter
    }

    pub fn is_shallow(flags: u16) -> bool {
        flags & Self::K_SHALLOW != 0
    }

    pub fn get_entry(s: &CStr, case_sensitive: bool) -> *mut BSStringPoolEntry {
        let loaded_fn = BS_STRING_POOL_GET_ENTRY_FN.get()
            .expect("Need to Call load_bs_string_pool_get_entry_fn() before using BSStringPoolEntry::get_entry()");

        let s = s.as_ptr();
        let mut result = std::ptr::null_mut();
        unsafe { loaded_fn(addr_of_mut!(result), s, case_sensitive) };
        result
    }
}

pub type BSStringPoolGetEntryFn = unsafe extern "C" fn (result: *mut *mut BSStringPoolEntry, string: *const std::ffi::c_char, case_sensitive: bool);

pub static BS_STRING_POOL_GET_ENTRY_FN: OnceLock<BSStringPoolGetEntryFn> = OnceLock::new();

pub fn load_bs_string_pool_get_entry_fn(address_library: &AddressLibrary) -> anyhow::Result<()> {
    let ptr = address_library.get_ptr(507142)?;
    let ptr = unsafe { std::mem::transmute::<_, BSStringPoolGetEntryFn>(ptr) };
    let _ = BS_STRING_POOL_GET_ENTRY_FN.set(ptr);

    Ok(())
}

#[struct_layout(size = 0x08)]
pub struct BSFixedString {
    #[layout(offset = 0x00)]
    pub data: SendMutPtr<BSStringPoolEntry>,
}

impl BSFixedString {
    pub fn default() -> Self {
        Self::new(SendMutPtr(std::ptr::null_mut()))
    }

    pub fn from_str(s: &CStr, case_sensitive: bool) -> Self {
        Self::new(SendMutPtr(BSStringPoolEntry::get_entry(s, case_sensitive)))
    }
}

#[struct_layout(size = 0x08)]
pub struct BGSLocalizedString {
    #[layout(offset = 0x00)]
    pub data: BSFixedString,
}

#[struct_layout(size = 0x10)]
pub struct TESFullName {
    #[layout(offset = 0x08)]
    pub full_name: BGSLocalizedString,
}

#[struct_layout(size = 0x3C0)]
pub struct TESFile {
    #[layout(offset = 0x70)]
    pub filename: [u8; 260],
    #[layout(offset = 0x334)]
    pub flags: u32,
    #[layout(offset = 0x370)]
    pub compile_index: u8,
    #[layout(offset = 0x372)]
    pub small_file_compile_index: u16,
}

#[struct_layout(size = 0x30)]
pub struct TESFileCollection {
    #[layout(offset = 0x00)]
    pub files: BSTArray<*mut TESFile>,
    #[layout(offset = 0x18)]
    pub small_files: BSTArray<*mut TESFile>,
}

#[struct_layout(size = 0x1020)]
pub struct TESDataHandler {
    #[layout(offset = 0x0FB0)]
    pub files: BSSimpleListNode<*mut TESFile>,
    #[layout(offset = 0x0FC0)]
    pub compiled_file_collection: TESFileCollection,
}

impl TESDataHandler {
    pub fn get_singleton(address_library: &AddressLibrary) -> anyhow::Result<*mut *mut TESDataHandler> {
        let data_handler = address_library
            .get_ptr(711558)
            .map(|ptr| ptr.cast::<*mut TESDataHandler>())?;
        if data_handler.is_null() {
            return Err(anyhow!("**TESDataHandler found to be null"));
        }

        Ok(data_handler)
    }
}

#[repr(C)]
pub struct TESFormVTABLE {
    _0: [usize; 0x39],
    pub get_form_editor_len: unsafe extern "C" fn(this: *mut TESForm) -> u32,
    pub get_form_editor_id: unsafe extern "C" fn(this: *mut TESForm) -> *const std::ffi::c_char,
}

impl TESFormVTABLE {
    pub fn load(address_library: &AddressLibrary) -> anyhow::Result<*const Self> {
        Ok(address_library.get_ptr(161818)? as *const _ as *const Self)
    }
}

#[struct_layout(size = 0x20)]
#[derive(Copy, Clone)]
pub struct TESForm {
    #[layout(offset = 0x08)]
    pub source_files: *mut BSStaticArray<*mut TESFile>,
    #[layout(offset = 0x10)]
    pub form_flags: u32,
    #[layout(offset = 0x14)]
    pub form_id: u32,
    #[layout(offset = 0x18)]
    pub in_game_form_flags: u16,
    #[layout(offset = 0x1A)]
    pub form_type: u8,
}

impl TESForm {
    pub const FORM_TYPE_ZOOM: u8 = 0x92;  // 92 ZOOM X BGSZoomData
}

pub type GetFileFn = unsafe extern "C" fn(this: *mut TESForm, a_index: i32) -> *mut TESFile;

pub fn load_get_file_fn(address_library: &AddressLibrary) -> anyhow::Result<GetFileFn> {
    let ptr = address_library.get_ptr(1376557)?;
    Ok(unsafe { std::mem::transmute::<_, GetFileFn>(ptr) })
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct BSTArrayHeapAllocator<T> {
    pub data: *mut T,
    pub capacity: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct BSTArray<T> {
    pub allocator: BSTArrayHeapAllocator<T>,
    pub size: u32,
}

impl<T> BSTArray<T> {
    pub fn as_slice(&self) -> *mut [T] {
        if self.allocator.data.is_null() {
            return &mut [][..] as *mut _;
        }

        unsafe {
            std::slice::from_raw_parts_mut(
                self.allocator.data,
                self.size as usize,
            ) as *mut _
        }
    }
}

#[repr(C)]
pub struct BSStaticArray<T> {
    pub data: *mut T,
    pub size: u32,
}

#[struct_layout(size = 0x450)]
pub struct bhkCharacterController {
    #[layout(offset = 0x334)]
    pub pitch_angle: f32
}

#[struct_layout(size = 0x4C0)]
pub struct MiddleHighProcessData {
    #[layout(offset = 0x0B8)]
    pub rotation: [f32; 3],
    #[layout(offset = 0x288)]
    pub equipped_items: BSTArray<EquippedItem>,
    #[layout(offset = 0x3E0)]
    pub char_controller: *mut bhkCharacterController
}

#[struct_layout(size = 0xE8)]
pub struct AIProcess {
    #[layout(offset = 0x00)]
    pub middle_low: *mut std::ffi::c_void,
    #[layout(offset = 0x08)]
    pub middle_high: *mut MiddleHighProcessData,
}

#[struct_layout(size = 0x10)]
pub struct BGSObjectInstance {
    #[layout(offset = 0x00)]
    pub form: *mut TESForm,
    #[layout(offset = 0x08)]
    pub instance_data: *mut TBO_InstanceData,
}

#[struct_layout(size = 0x28)]
pub struct EquippedItem {
    #[layout(offset = 0x00)]
    pub item: BGSObjectInstance,
    #[layout(offset = 0x10)]
    pub equip_slot: *mut std::ffi::c_void,
    #[layout(offset = 0x18)]
    pub equip_index: u32,
    #[layout(offset = 0x20)]
    pub data: *mut std::ffi::c_void,
}


#[struct_layout(size = 0x18)]
#[derive(Copy, Clone)]
pub struct BGSZoomDataInner {
    #[layout(offset = 0x00)]
    pub zoom_multiplier: f32,
    #[layout(offset = 0x04)]
    pub overlay: u32,
    #[layout(offset = 0x08)]
    pub image_space_modifier_form_id: u32,
    #[layout(offset = 0x0C)]
    pub camera_offset: [f32; 3],
}

#[struct_layout(size = 0x40)]
#[derive(Copy, Clone)]
pub struct BGSZoomData {
    #[layout(offset = 0x00)]
    pub form: TESForm,
    #[layout(offset = 0x20)]
    pub zoom_data: BGSZoomDataInner,
    #[layout(offset = 0x38)]
    pub image_space_modifier: *mut std::ffi::c_void,
}

#[struct_layout(size = 0x30)]
#[derive(Copy, Clone)]
pub struct RangedData {
    #[layout(offset = 0x20)]
    pub sighted_transition_seconds: f32,
}

#[struct_layout(size = 0x138)]
pub struct TESObjectWEAPData {
    #[layout(offset = 0x00)]
    pub instance_data_base: TBO_InstanceData,
    #[layout(offset = 0x80)]
    pub keywords: *mut BGSKeywordForm,
    #[layout(offset = 0x90)]
    pub zoom_data: *mut BGSZoomData,
    #[layout(offset = 0x98)]
    pub ranged_data: *mut RangedData,
}

#[struct_layout(size = 0x300)]
pub struct TESObjectWEAP {
    #[layout(offset = 0x00)]
    pub form: TESForm,
    #[layout(offset = 0x68)]
    pub full_name: TESFullName,
    #[layout(offset = 0x198)]
    pub weapon_data: TESObjectWEAPData,
}

#[struct_layout(size = 0x10)]
pub struct TBO_InstanceData {
    #[layout(offset = 0x0)]
    pub ref_counter: BSIntrusiveRefCounted,
}

#[struct_layout(size = 0x8)]
pub struct BGSModObjectIndexData {
    #[layout(offset = 0x0)]
    pub object_id: u32,
    #[layout(offset = 0x4)]
    pub index: u8,
    #[layout(offset = 0x5)]
    pub rank: u8,
    #[layout(offset = 0x6)]
    pub disabled: u8,
}

#[struct_layout(size = 0x28)]
pub struct BGSObjectInstanceExtra {
    #[layout(offset = 0x00)]
    pub extra_data: BSExtraData,
    #[layout(offset = 0x18)]
    pub values: *mut BSTDataBuffer<1>,
    #[layout(offset = 0x20)]
    pub item_index: u16,
}

impl BGSObjectInstanceExtra {
    pub fn get_index_data(this: *mut BGSObjectInstanceExtra) -> *mut [BGSModObjectIndexData] {
        let values = unsafe { *(*this).values };
        values.get_buffer::<BGSModObjectIndexData>(0)
    }
}

#[struct_layout(size = 0x58)]
pub struct BipedObject {
    #[layout(offset = 0x00)]
    pub parent: BGSObjectInstance,
    #[layout(offset = 0x10)]
    pub mod_extra: *mut BGSObjectInstanceExtra,
}

#[struct_layout(size = 0x1E58)]
pub struct BipedAnim {
    #[layout(offset = 0x0010)]
    pub objects: [BipedObject; 44],
}

impl BipedAnim {
    pub const WEAPON_GUN: usize = 41;
}

#[struct_layout(size = 0x10)]
pub struct ActorState {
    #[layout(offset = 0x08)]
    pub bit_field: u64
}

impl ActorState {
    pub const AIM_MASK: u64 = 0b00001100000000000000000000000000000000000000000000000;
}

#[struct_layout(size = 0x490)]
pub struct Actor {
    #[layout(offset = 0x128)]
    pub actor_state: ActorState,
    #[layout(offset = 0x300)]
    pub current_process: *mut AIProcess,
    #[layout(offset = 0x428)]
    pub biped: *mut BipedAnim,
}

#[struct_layout(size = 0xE10)]
pub struct PlayerCharacter {
    #[layout(offset = 0x000)]
    pub actor: Actor,
    #[layout(offset = 0xB70)]
    pub first_person_biped_anim: *mut BipedAnim,
    #[layout(offset = 0xB78)]
    pub first_person_3d: *mut NiNode,
    #[layout(offset = 0xB80)]
    pub first_person_torso: *mut NiAVObject,
    #[layout(offset = 0xB88)]
    pub first_person_eye: *mut NiAVObject,
}

impl PlayerCharacter {
    pub fn get_singleton(address_library: &AddressLibrary) -> anyhow::Result<*mut *mut PlayerCharacter> {
        let player = address_library
            .get_ptr(303410)
            .map(|ptr| ptr.cast::<*mut PlayerCharacter>())?;
        if player.is_null() {
            return Err(anyhow!("**PlayerCharacter found to be null"));
        }

        Ok(player)
    }
}