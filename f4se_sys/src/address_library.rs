use std::ffi::OsString;
use std::fs::File;
use std::os::windows::prelude::*;

use anyhow::anyhow;
use memmap2::Mmap;
use tracing::info;

use crate::version::Version;

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct MappingPair {
    id: u64,
    offset: u64,
}

pub struct AddressLibrary {
    _mapped_file: File,
    mem_map: Mmap,
    base_address: *mut std::ffi::c_void,
}

impl AddressLibrary {
    pub fn new(runtime_version: Version) -> anyhow::Result<Self> {
        let module_filename = std::env::var_os("F4SE_RUNTIME")
            .unwrap_or_else(|| OsString::from("Fallout4.exe"));

        let module_filename_w = module_filename.encode_wide()
            .chain(std::iter::once(0))
            .collect::<Vec<_>>().into_boxed_slice();

        let module_handle = unsafe { winapi::um::libloaderapi::GetModuleHandleW(module_filename_w.as_ptr()) };
        if module_handle.is_null() {
            return Err(anyhow!("Failed get module handle for fallout 4 runtime"));
        }

        let base_address = module_handle.cast::<std::ffi::c_void>();

        let mapping_file_path = format!("Data/F4SE/Plugins/version-{}-{}-{}-{}.bin",
                                        runtime_version.major(), runtime_version.minor(), runtime_version.build(), runtime_version.sub()
        );

        let mapped_file = std::fs::OpenOptions::new()
            .read(true)
            .write(false)
            .share_mode(1) // FILE_SHARE_READ
            .open(&mapping_file_path)?;

        let mem_map = unsafe {
            Mmap::map(&mapped_file)?
        };

        if mem_map.as_ptr().align_offset(std::mem::align_of::<MappingPair>()) != 0 {
            return Err(anyhow!("Memory mapped mappings file invalid alignment, this should be impossible"));
        }

        Ok(Self {
            _mapped_file: mapped_file,
            mem_map,
            base_address,
        })
    }

    pub fn get_ptr(&self, id: u64) -> anyhow::Result<*mut std::ffi::c_void> {
        Ok({
            let offset = self.get_offset(id)?;
            unsafe {
                self.base_address.offset(offset)
            }
        })
    }

    // Given an offset, find the mapping pairs with offset that is within [upper_bound -range, upper_bound]
    #[allow(dead_code)]
    pub fn reverse_scan(&self, offset_upper_bound: u64, range: u64) -> anyhow::Result<Vec<MappingPair>> {
        let slice = self.get_typed_slice()?;
        let mut matches = slice.iter()
            .filter(|p| offset_upper_bound - range <= p.offset && p.offset <= offset_upper_bound)
            // .ok_or_else(|| anyhow!("No offset <= given upper bound has a mapping"))
            .copied()
            .collect::<Vec<_>>();

        matches.sort_by_key(|p| p.offset);
        Ok(matches)
    }

    pub fn base_address(&self) -> *mut std::ffi::c_void {
        self.base_address
    }

    fn get_typed_slice(&self) -> anyhow::Result<&[MappingPair]> {
        let as_u64 = unsafe {
            std::slice::from_raw_parts(
                self.mem_map.as_ptr() as *const u64,
                self.mem_map.len() / std::mem::size_of::<u64>(),
            )
        };

        let (len, data) = as_u64.split_first()
            .ok_or_else(|| anyhow!("Memory map file is too small"))?;
        let len = *len as usize;

        if len > data.len() / 2 {
            return Err(anyhow!("Memory map file length header value is smaller then file size"));
        }

        Ok(unsafe {
            std::slice::from_raw_parts(
                data.as_ptr() as *const MappingPair,
                len,
            )
        })
    }

    fn get_offset(&self, id: u64) -> anyhow::Result<isize> {
        let slice = self.get_typed_slice()?;
        let index = slice.binary_search_by_key(&id, |pair| pair.id)
            .unwrap_or_else(|e| {
                if e < slice.len() {
                    info!("Exact memory id ({}) not found, using next: {}", id, slice[e].id);
                }
                e
            });
        if index >= slice.len() {
            return Err(anyhow!("Failed to find offset with id: {id}"))
        }
        Ok(slice[index].offset as isize)
    }
}