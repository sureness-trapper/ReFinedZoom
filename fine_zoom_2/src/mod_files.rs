use std::cmp::Ordering;
use std::ffi::CStr;
use std::fmt::{Display, Formatter, LowerHex, UpperHex};
use std::ptr::addr_of_mut;
use ahash::AHashMap;
use tracing::error;
use f4se_sys::ffi::player_weapon::BSSimpleListNode;
use crate::addresses::LoadedAddresses;

#[derive(Copy, Clone, Eq, PartialEq, Hash, Debug)]
pub enum ModPrefix {
    Normal {
        prefix: u8
    },
    Small {
        prefix: u16
    }
}

impl Display for ModPrefix {
    fn fmt(&self, f: &mut Formatter<'_>) -> std::fmt::Result {
        write!(f, "{}", self.map(0))
    }
}

impl UpperHex for ModPrefix {
    fn fmt(&self, f: &mut Formatter<'_>) -> std::fmt::Result {
        write!(f, "{:X}", self.map(0))
    }
}

impl LowerHex for ModPrefix {
    fn fmt(&self, f: &mut Formatter<'_>) -> std::fmt::Result {
        write!(f, "{:x}", self.map(0))
    }
}

impl PartialOrd for ModPrefix {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

impl Ord for ModPrefix {
    fn cmp(&self, other: &Self) -> Ordering {
        match (self, other) {
            (ModPrefix::Small { .. }, ModPrefix::Normal { .. }) => Ordering::Less,
            (ModPrefix::Normal { .. }, ModPrefix::Small { .. }) => Ordering::Greater,
            (ModPrefix::Small { prefix: lhs }, ModPrefix::Small { prefix: rhs }) => lhs.cmp(rhs),
            (ModPrefix::Normal { prefix: lhs }, ModPrefix::Normal { prefix: rhs }) => lhs.cmp(rhs),
        }
    }
}

impl ModPrefix {
    pub fn map(&self, base_form_id: u32) -> u32 {
        match self {
            ModPrefix::Normal { prefix } => {
                ((*prefix as u32) << 24) | (base_form_id & 0xFFFFFF)
            }
            ModPrefix::Small { prefix } => {
                0xFE000000 | ((*prefix as u32 & 0xFFF) << 12) | (base_form_id & 0xFFF)
            }
        }
    }

    /// Returns None for 0xFF prefix, which is invalid for this use.
    pub fn extract_prefix(form_id: u32) -> Option<ModPrefix> {
        let prefix = (form_id >> 24) as u8;
        if prefix == 0xFF {
            None
        } else if prefix != 0xFE {
            Some(ModPrefix::Normal { prefix })
        } else {
            let prefix = ((form_id >> 12) & 0xFFF) as u16;
            Some(ModPrefix::Small { prefix })
        }
    }
}

#[derive(Debug)]
pub struct ModData {
    pub filename: String,
    pub prefix: ModPrefix,
    pub _flags: u32,
    pub load_order: usize,
}

#[derive(Debug)]
pub struct ModLookup {
    /// Will be sorted by load_order
    pub loaded_mods: Vec<ModData>
}

impl ModLookup {
    pub fn new(loaded_addresses: &LoadedAddresses) -> Self {
        let data_handler_ptr = unsafe { *loaded_addresses.data_handler_ptr.0 };
        assert!(!data_handler_ptr.is_null());

        let mut load_order_lookup = AHashMap::<String, usize>::new();

        let files = BSSimpleListNode::collect(unsafe { addr_of_mut!((*data_handler_ptr).files) });
        for (i, file) in files.into_iter().enumerate() {
            let filename = unsafe { (*file).filename.as_ptr() };
            let filename = unsafe { CStr::from_ptr(filename as *const _) };
            if let Ok(filename) = filename.to_str() {
                load_order_lookup.insert(filename.to_string(), i);
            } else {
                error!("Unable to handle plugin with name that is not valid ut8: {:?}, skipping", filename.to_string_lossy());
            }
        }

        let mut loaded_mods = Vec::new();

        let files = unsafe { (*data_handler_ptr).compiled_file_collection.files }.as_slice();
        let small_files = unsafe { (*data_handler_ptr).compiled_file_collection.small_files }.as_slice();

        for file in iter_ptr_slice(files) {
            let prefix = unsafe { (*file).compile_index };
            let flags = unsafe { (*file).flags };
            let filename = unsafe { (*file).filename.as_ptr() };
            let filename = unsafe { CStr::from_ptr(filename as *const _) };
            let Ok(filename) = filename.to_str() else {
                continue;
            };

            let Some(load_order) = load_order_lookup.get(filename).copied() else {
                error!("Somehow {filename} was in `data_handler_ptr.compiled_file_collection.files` but not in `data_handler_ptr.files`, skipping");
                continue;
            };

            loaded_mods.push(ModData {
                filename: filename.to_string(),
                prefix: ModPrefix::Normal { prefix },
                _flags: flags,
                load_order,
            });
        }

        for small_file in iter_ptr_slice(small_files) {
            let prefix = unsafe { (*small_file).small_file_compile_index };
            let flags = unsafe { (*small_file).flags };
            let filename = unsafe { (*small_file).filename.as_ptr() };
            let filename = unsafe { CStr::from_ptr(filename as *const _) };
            let Ok(filename) = filename.to_str() else {
                continue;
            };

            let Some(load_order) = load_order_lookup.get(filename).copied() else {
                error!("Somehow {filename} was in `data_handler_ptr.compiled_file_collection.small_files` but not in `data_handler_ptr.files`, skipping");
                continue;
            };

            loaded_mods.push(ModData {
                filename: filename.to_string(),
                prefix: ModPrefix::Small { prefix },
                _flags: flags,
                load_order,
            });
        }

        loaded_mods.sort_unstable_by_key(|m| m.load_order);

        Self {
            loaded_mods
        }
    }
}

fn iter_ptr_slice<T>(slice: *mut [*mut T]) -> impl Iterator<Item=*mut T> {
    let len = unsafe { (*slice).len() };
    (0..len).map(move |i| {
        unsafe { *((*slice).as_mut_ptr().offset(i as isize)) }
    })
}