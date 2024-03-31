pub mod version;
pub mod plugin_api;
pub mod ffi;
pub mod address_library;
mod logging;

#[macro_export]
macro_rules! register_plugin {
    ($plugin_ty:ty) => {

        #[allow(unused_variables)]
        const F4SE_PLUGIN_QUERY_FN_TYPE_TEST: $crate::ffi::plugin_api::F4SEPluginQueryFn = F4SEPlugin_Query;
        #[allow(unused_variables)]
        const F4SE_PLUGIN_LOAD_FN_TYPE_TEST: $crate::ffi::plugin_api::F4SEPluginLoadFn = F4SEPlugin_Load;

        #[no_mangle]
        unsafe extern "C" fn F4SEPlugin_Query(f4se: *const $crate::ffi::plugin_api::F4SEInterface, info: *mut $crate::ffi::plugin_api::PluginInfo) -> bool {
            $crate::plugin_api::plugin_query_interop::<$plugin_ty>(f4se, info)
        }

        #[no_mangle]
        unsafe extern "C" fn F4SEPlugin_Load(f4se: *const $crate::ffi::plugin_api::F4SEInterface) -> bool {
            $crate::plugin_api::plugin_load_interop::<$plugin_ty>(f4se)
        }
    };
}
