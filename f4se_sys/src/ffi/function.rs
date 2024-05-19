use std::cell::UnsafeCell;
use std::ffi::{CStr, CString};
use std::ptr::addr_of;
use std::sync::atomic::AtomicU32;
use std::sync::OnceLock;

use tracing::error;

use struct_layout::struct_layout;

use crate::address_library::AddressLibrary;
use crate::ffi::player_weapon::{BSFixedString, BSIntrusiveRefCounted};

#[repr(C)]
pub enum FunctionType
{
    Normal,
    PropertyGetter,
    PropertySetter,
}

#[repr(C)]
pub enum CallResult
{
    Completed,
    SetupForVM,
    InProgress,
    FailedRetry,
    FailedAbort,
}

#[struct_layout(size = 0x40)]
pub struct StackFrame {
    #[layout(offset = 0x0)]
    pub parent: *mut Stack,
}

#[struct_layout(size = 0xA8)]
pub struct Stack {}

#[struct_layout(size = 0xA0)]
pub struct ErrorLogger {}

pub enum VirtualMachine {}

#[struct_layout(size = 0x10)]
pub struct Variable {
    #[layout(offset = 0x0)]
    pub var_type: TypeInfo,
}

#[struct_layout(size = 0xA8)] // 0xA8 = 0x8 * 0x15
pub struct IFunctionVTable {
    #[layout(offset = 0x0)]
    pub destructor: unsafe extern "C" fn(this: *mut IFunction),
    #[layout(offset = 0x8)]
    pub get_name: unsafe extern "C" fn(this: *const IFunction) -> *const BSFixedString,
    // 01
    #[layout(offset = 0x10)]
    pub get_object_type_name: unsafe extern "C" fn(this: *const IFunction) -> *const BSFixedString,
    // 02
    #[layout(offset = 0x18)]
    pub get_state_name: unsafe extern "C" fn(this: *const IFunction) -> *const BSFixedString,
    // 03
    #[layout(offset = 0x20)]
    pub get_return_type: unsafe extern "C" fn(this: *const IFunction, out: *mut TypeInfo) -> *mut TypeInfo,
    // 04
    #[layout(offset = 0x28)]
    pub get_param_count: unsafe extern "C" fn(this: *const IFunction) -> u32,
    // 05
    #[layout(offset = 0x30)]
    pub get_param: unsafe extern "C" fn(this: *const IFunction, param: u32, param_name_out: *mut BSFixedString, param_type_out: *mut TypeInfo),
    // 06
    #[layout(offset = 0x38)]
    pub get_stack_frame_size: unsafe extern "C" fn(this: *const IFunction) -> u32,
    // 07
    #[layout(offset = 0x40)]
    pub get_is_native: unsafe extern "C" fn(this: *const IFunction) -> bool,
    // 08
    #[layout(offset = 0x48)]
    pub get_is_static: unsafe extern "C" fn(this: *const IFunction) -> bool,
    // 09
    #[layout(offset = 0x50)]
    pub get_is_empty: unsafe extern "C" fn(this: *const IFunction) -> bool,
    // 0A
    #[layout(offset = 0x58)]
    pub get_function_type: unsafe extern "C" fn(this: *const IFunction) -> FunctionType,
    // 0B
    #[layout(offset = 0x60)]
    pub get_user_flags: unsafe extern "C" fn(this: *const IFunction) -> u32,
    // 0C
    #[layout(offset = 0x68)]
    pub get_doc_string: unsafe extern "C" fn(this: *const IFunction) -> *const BSFixedString,
    // 0D
    #[layout(offset = 0x70)]
    pub insert_locals: unsafe extern "C" fn(this: *const IFunction, frame: *mut StackFrame),
    // 0E
    #[layout(offset = 0x78)]
    pub call: unsafe extern "C" fn(this: *const IFunction, stack: *mut *mut Stack, error_logger: *mut ErrorLogger, vm: *mut VirtualMachine, in_script_tasklet: bool) -> CallResult,
    // 0F
    #[layout(offset = 0x80)]
    pub get_source_filename: unsafe extern "C" fn(this: *const IFunction) -> *const BSFixedString,
    // 10
    #[layout(offset = 0x88)]
    pub translate_ipto_line_number: unsafe extern "C" fn(this: *const IFunction, ip: u32, line_number_out: *mut u32) -> bool,
    // 11
    #[layout(offset = 0x90)]
    pub get_var_name_for_stack_index: unsafe extern "C" fn(this: *const IFunction, index: u32, variable_name_out: *mut BSFixedString) -> bool,
    // 12
    #[layout(offset = 0x98)]
    pub can_be_called_from_tasklets: unsafe extern "C" fn(this: *const IFunction) -> bool,
    // 13
    #[layout(offset = 0xA0)]
    pub set_callable_from_tasklets: unsafe extern "C" fn(this: *mut IFunction, tasklet_callback: bool), // 14
}

#[struct_layout(size = 0x10)]
pub struct IFunction {
    #[layout(offset = 0x0)]
    pub v_table: *const IFunctionVTable,
    #[layout(offset = 0x8)]
    pub ref_count: BSIntrusiveRefCounted,
}

#[struct_layout(size = 0xB8)] // 0xB8 = 0x8 * 0x17
pub struct FunctionBaseVTable {
    #[layout(offset = 0x0)]
    pub parent: IFunctionVTable,
    #[layout(offset = 0xA8)]
    pub has_stub: unsafe extern "C" fn(this: *const NativeFunctionBase) -> bool,
    #[layout(offset = 0xB0)]
    pub marshall_and_dispatch: unsafe extern "C" fn(this: *const NativeFunctionBase, self_: *mut Variable, vm: *mut VirtualMachine, stack_id: u32, ret_val: *mut Variable, stack_frame: *const StackFrame) -> bool,
}

#[repr(C)]
pub struct BSTTuple<T1, T2> {
    pub first: T1,
    pub second: T2,
}

#[derive(Copy, Clone)]
#[struct_layout(size = 0x8)]
pub struct TypeInfo {
    #[layout(offset = 0x0)]
    pub inner: usize,
}

impl TypeInfo {
    pub fn default() -> Self {
        Self::new(0)
    }
}

#[derive(Copy, Clone)]
#[struct_layout(size = 0x10)]
pub struct VDescTable {
    #[layout(offset = 0x00)]
    pub entries: *mut BSTTuple<BSFixedString, TypeInfo>,
    #[layout(offset = 0x08)]
    pub param_count: u16,
    #[layout(offset = 0x0A)]
    pub total_entries: u16,
}

impl VDescTable {
    pub fn init(params: u16, locals: u16) -> Self {
        let total = params + locals;
        let entries = if total > 0 {
            let mut vec = Vec::<UnsafeCell<BSTTuple<BSFixedString, TypeInfo>>>::new();
            vec.resize_with(total as usize, || UnsafeCell::new(BSTTuple {
                first: BSFixedString::default(),
                second: TypeInfo::default(),
            }));
            Vec::leak(vec).as_mut_ptr() as *mut _
        } else {
            std::ptr::null_mut()
        };

        Self::new(
            entries,
            params,
            total,
        )
    }
}

#[struct_layout(size = 0x50)]
pub struct NativeFunctionBase {
    #[layout(offset = 0x0)]
    pub v_table: *const FunctionBaseVTable,
    #[layout(offset = 0x8)]
    pub ref_count: BSIntrusiveRefCounted,
    // BSFixedString name;                   // 10
    #[layout(offset = 0x10)]
    name: BSFixedString,
    // BSFixedString objName;                // 18
    #[layout(offset = 0x18)]
    obj_name: BSFixedString,
    // BSFixedString stateName{ "" };        // 20
    #[layout(offset = 0x20)]
    state_name: BSFixedString,
    // TypeInfo retType;                     // 28
    #[layout(offset = 0x28)]
    ret_type: TypeInfo,
    // Internal::VDescTable descTable;       // 30
    #[layout(offset = 0x30)]
    desc_table: VDescTable,
    // bool isStatic;                        // 40
    #[layout(offset = 0x40)]
    is_static: u8,
    // bool isCallableFromTasklet{ false };  // 41
    #[layout(offset = 0x41)]
    is_callable_from_tasklet: u8,
    // bool isLatent;                        // 42
    #[layout(offset = 0x42)]
    is_latent: u8,
    // std::uint32_t userFlags{ 0 };         // 44
    #[layout(offset = 0x44)]
    user_flags: u32,
    // BSFixedString docString;              // 48
    #[layout(offset = 0x48)]
    doc_string: BSFixedString,
}

impl NativeFunctionBase {
    pub fn init(v_table: *const FunctionBaseVTable, object: &CStr, function: &CStr, param_count: u16, is_static: bool, is_latent: bool) -> Self {
        let result = Self::new(
            v_table,
            BSIntrusiveRefCounted::new(AtomicU32::new(0)),
            BSFixedString::from_str(function, false),
            BSFixedString::from_str(object, false),
            BSFixedString::from_str(c"", false),
            TypeInfo::default(),
            VDescTable::init(param_count, 0),
            is_static as u8,
            0,
            is_latent as u8,
            0,
            BSFixedString::default(),
        );

        let entries = result.desc_table.entries;
        for i in 0..param_count {
            let e = unsafe { entries.offset(i as isize) };
            let s = CString::new(format!("param{i}")).unwrap();
            let s = BSFixedString::from_str(s.as_c_str(), false);
            unsafe { (*e).first = s; }
        }

        result
    }

    pub unsafe extern "C" fn destructor(_this: *mut IFunction) {}
    pub unsafe extern "C" fn get_name(this: *const IFunction) -> *const BSFixedString {
        addr_of!((*(this as *const Self)).name)
    }
    pub unsafe extern "C" fn get_object_type_name(this: *const IFunction) -> *const BSFixedString {
        addr_of!((*(this as *const Self)).obj_name)
    }
    pub unsafe extern "C" fn get_state_name(this: *const IFunction) -> *const BSFixedString {
        addr_of!((*(this as *const Self)).state_name)
    }
    pub unsafe extern "C" fn get_return_type(this: *const IFunction, out: *mut TypeInfo) -> *mut TypeInfo {
        *out = (*(this as *const Self)).ret_type;
        out
    }
    pub unsafe extern "C" fn get_param_count(this: *const IFunction) -> u32 {
        (*(this as *const Self)).desc_table.total_entries as u32
    }
    pub unsafe extern "C" fn get_param(this: *const IFunction, param: u32, param_name_out: *mut BSFixedString, param_type_out: *mut TypeInfo) {
        let desc_table = (*(this as *const Self)).desc_table;

        let param_name;
        let param_type;
        if param < desc_table.param_count as u32 {
            let e = desc_table.entries.offset(param as isize);
            param_name = std::ptr::read(addr_of!((*e).first));
            param_type = std::ptr::read(addr_of!((*e).second));
        } else {
            param_name = BSFixedString::from_str(c"", false);
            param_type = TypeInfo::default();
        }

        std::ptr::write(param_name_out, param_name);
        std::ptr::write(param_type_out, param_type);
    }
    pub unsafe extern "C" fn get_stack_frame_size(this: *const IFunction) -> u32 {
        (*(this as *const Self)).desc_table.total_entries as u32
    }
    pub unsafe extern "C" fn get_is_native(_this: *const IFunction) -> bool {
        true
    }
    pub unsafe extern "C" fn get_is_static(this: *const IFunction) -> bool {
        (*(this as *const Self)).is_static != 0
    }
    pub unsafe extern "C" fn get_is_empty(_this: *const IFunction) -> bool {
        false
    }
    pub unsafe extern "C" fn get_function_type(_this: *const IFunction) -> FunctionType {
        FunctionType::Normal
    }
    pub unsafe extern "C" fn get_user_flags(this: *const IFunction) -> u32 {
        (*(this as *const Self)).user_flags
    }
    pub unsafe extern "C" fn get_doc_string(this: *const IFunction) -> *const BSFixedString {
        addr_of!((*(this as *const Self)).doc_string)
    }
    pub unsafe extern "C" fn insert_locals(_this: *const IFunction, _frame: *mut StackFrame) {}
    pub unsafe extern "C" fn call(this: *const IFunction, stack: *mut *mut Stack, error_logger: *mut ErrorLogger, vm: *mut VirtualMachine, in_script_tasklet: bool) -> CallResult {
        let f = *NATIVE_FUNCTION_BASE_CALL.get().expect("Must call load_native_function_base_call() before NativeFunctionBase::init()");
        f(this, stack, error_logger, vm, in_script_tasklet)
    }
    pub unsafe extern "C" fn get_source_filename(_this: *const IFunction) -> *const BSFixedString {
        NATIVE_SOURCE_FILENAME
            .get_or_init(|| BSFixedString::from_str(c"<native>", false))
            as *const _
    }
    pub unsafe extern "C" fn translate_ipto_line_number(_this: *const IFunction, _ip: u32, line_number_out: *mut u32) -> bool {
        *line_number_out = 0;
        false
    }
    pub unsafe extern "C" fn get_var_name_for_stack_index(this: *const IFunction, index: u32, variable_name_out: *mut BSFixedString) -> bool {
        let desc_table = (*(this as *const Self)).desc_table;

        if index < desc_table.total_entries as u32 {
            let e = desc_table.entries.offset(index as isize);
            std::ptr::write(variable_name_out, std::ptr::read(addr_of!((*e).first)));
            true
        } else {
            std::ptr::write(variable_name_out, BSFixedString::from_str(c"", false));
            false
        }
    }
    pub unsafe extern "C" fn can_be_called_from_tasklets(this: *const IFunction) -> bool {
        (*(this as *const Self)).is_callable_from_tasklet != 0
    }
    pub unsafe extern "C" fn set_callable_from_tasklets(this: *mut IFunction, tasklet_callback: bool) {
        (*(this as *mut Self)).is_callable_from_tasklet = tasklet_callback as u8;
    }

    pub unsafe extern "C" fn has_stub(_this: *const NativeFunctionBase) -> bool {
        unimplemented!("Must implement")
    }

    pub unsafe extern "C" fn marshall_and_dispatch(_this: *const NativeFunctionBase, _self_: *mut Variable, _vm: *mut VirtualMachine, _stack_id: u32, _ret_val: *mut Variable, _stack_frame: *const StackFrame) -> bool {
        unimplemented!("Must implement")
    }
}

pub static NATIVE_SOURCE_FILENAME: OnceLock<BSFixedString> = OnceLock::new();

pub static NATIVE_FUNCTION_BASE_CALL: OnceLock<unsafe extern "C" fn(this: *const IFunction, stack: *mut *mut Stack, error_logger: *mut ErrorLogger, vm: *mut VirtualMachine, in_script_tasklet: bool) -> CallResult> = OnceLock::new();

pub fn load_native_function_base_call(address_library: &AddressLibrary) -> anyhow::Result<()> {
    let ptr = address_library.get_ptr(571037)?;
    let ptr = unsafe { std::mem::transmute::<_, _>(ptr) };
    let _ = NATIVE_FUNCTION_BASE_CALL.set(ptr);

    Ok(())
}

pub static FUNCTION_BASE_VTABLE: FunctionBaseVTable = FunctionBaseVTable::new(
    IFunctionVTable::new(
        NativeFunctionBase::destructor,
        NativeFunctionBase::get_name,
        NativeFunctionBase::get_object_type_name,
        NativeFunctionBase::get_state_name,
        NativeFunctionBase::get_return_type,
        NativeFunctionBase::get_param_count,
        NativeFunctionBase::get_param,
        NativeFunctionBase::get_stack_frame_size,
        NativeFunctionBase::get_is_native,
        NativeFunctionBase::get_is_static,
        NativeFunctionBase::get_is_empty,
        NativeFunctionBase::get_function_type,
        NativeFunctionBase::get_user_flags,
        NativeFunctionBase::get_doc_string,
        NativeFunctionBase::insert_locals,
        NativeFunctionBase::call,
        NativeFunctionBase::get_source_filename,
        NativeFunctionBase::translate_ipto_line_number,
        NativeFunctionBase::get_var_name_for_stack_index,
        NativeFunctionBase::can_be_called_from_tasklets,
        NativeFunctionBase::set_callable_from_tasklets,
    ),
    NativeFunctionBase::has_stub,
    NativeFunctionBase::marshall_and_dispatch,
);


pub static GLOBAL_0_FUNCTION_BASE_VTABLE: FunctionBaseVTable = FunctionBaseVTable::new(
    IFunctionVTable::new(
        NativeFunctionBase::destructor,
        NativeFunctionBase::get_name,
        NativeFunctionBase::get_object_type_name,
        NativeFunctionBase::get_state_name,
        NativeFunctionBase::get_return_type,
        NativeFunctionBase::get_param_count,
        NativeFunctionBase::get_param,
        NativeFunctionBase::get_stack_frame_size,
        NativeFunctionBase::get_is_native,
        NativeFunctionBase::get_is_static,
        NativeFunctionBase::get_is_empty,
        NativeFunctionBase::get_function_type,
        NativeFunctionBase::get_user_flags,
        NativeFunctionBase::get_doc_string,
        NativeFunctionBase::insert_locals,
        NativeFunctionBase::call,
        NativeFunctionBase::get_source_filename,
        NativeFunctionBase::translate_ipto_line_number,
        NativeFunctionBase::get_var_name_for_stack_index,
        NativeFunctionBase::can_be_called_from_tasklets,
        NativeFunctionBase::set_callable_from_tasklets,
    ),
    GlobalNativeFunction0::has_stub,
    GlobalNativeFunction0::marshall_and_dispatch,
);

#[repr(C)]
pub struct GlobalNativeFunction0 {
    base: NativeFunctionBase,
    stub: Box<dyn Fn()>,
}

impl GlobalNativeFunction0 {
    pub fn init(object: &CStr, function: &CStr, f: impl Fn() + 'static, latent: bool) -> Box<Self> {
        let base = NativeFunctionBase::init(
            addr_of!(GLOBAL_0_FUNCTION_BASE_VTABLE),
            object,
            function,
            0,
            true,
            latent,
        );

        Box::new(Self {
            base,
            stub: Box::new(f),
        })
    }

    pub unsafe extern "C" fn has_stub(_this: *const NativeFunctionBase) -> bool {
        true
    }

    pub unsafe extern "C" fn marshall_and_dispatch(this: *const NativeFunctionBase, _self_: *mut Variable, _vm: *mut VirtualMachine, _stack_id: u32, _ret_val: *mut Variable, stack_frame: *const StackFrame) -> bool {
        let stack = (*stack_frame).parent;

        if stack.is_null() {
            error!("native function called without relevant stack");
            return false;
        }

        ((*(this as *const Self)).stub)();

        true
    }
}

#[struct_layout(size = 0x1E8)] // = 0x3D * 0x8
pub struct IVirtualMachineVTable {
    // virtual bool BindNativeMethod(IFunction* a_function) = 0; // 1B
    #[layout(offset = 0xD8)] // = 0x1B * 0x8
    pub bind_native_method: unsafe extern "C" fn(this: *mut IVirtualMachine, func: *mut IFunction) -> bool,
}

#[struct_layout(size = 0x10)]
pub struct IVirtualMachine {
    #[layout(offset = 0x00)]
    pub v_table: *const IVirtualMachineVTable,
    #[layout(offset = 0x08)]
    pub ref_count: BSIntrusiveRefCounted,
}