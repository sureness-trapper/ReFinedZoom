use proc_macro::TokenStream;

use quote::{format_ident, quote};
use syn::{Attribute, AttrStyle, Error, Expr, Field, Fields, FieldsNamed, FieldsUnnamed, Ident, ItemStruct, Lit, LitInt, MetaNameValue, parenthesized, parse_macro_input, parse_quote, Token};
use syn::__private::Span;
use syn::punctuated::Punctuated;
use syn::spanned::Spanned;

/// Example:
/// ```
/// use struct_layout::struct_layout;
/// #[struct_layout(size = 0b00110100)]
///  pub struct Test {
///      #[layout(offset = 24)]
///      pub a: u32,
///      #[layout(offset = 0x24)]
///      pub b: u8,
/// }
/// ```
#[proc_macro_attribute]
pub fn struct_layout(args: TokenStream, input: TokenStream) -> TokenStream {
    let input = parse_macro_input!(input as ItemStruct);
    let args = parse_macro_input!(args with Punctuated::<MetaNameValue, Token![,]>::parse_terminated);

    inner(args, input.clone()).unwrap_or_else(|e| {
        let mut input = input;
        let _ = strip_field_parameters(&mut input.fields);
        let e = e.into_iter().map(|e| e.into_compile_error());
        let r= quote! {
            #(#e)*
            #input
        };
        r.into()
    })
}

fn inner(args: Punctuated::<MetaNameValue, Token![,]>, mut input: ItemStruct) -> Result<TokenStream, Vec<Error>> {
    let struct_representation = validate_representation(&mut input).map_err(|e| vec![e])?;
    let struct_parameters = parse_struct_level_parameters(args).map_err(|e| vec![e])?;
    let field_parameters = strip_field_parameters(&mut input.fields)?;

    let old_fields = std::mem::replace(&mut input.fields, Fields::Unit);
    let named = matches!(old_fields, Fields::Named(_));


    let validation = {
        let mut validation_checks = Vec::new();
        let struct_ident = &input.ident;
        let struct_size = struct_parameters.size;

        for (i, field) in old_fields.iter().enumerate() {
            let field_parameters = &field_parameters[i];
            let field_ident = Ident::new(&field_name(i, field), Span::call_site());
            let field_offset = field_parameters.offset;

            let validation_error = format!("Struct `{struct_ident}`'s #[struct_layout] failed: Field {field_ident} is at wrong offset");
            validation_checks.push(quote! {
                if ::std::mem::offset_of!(#struct_ident, #field_ident) != #field_offset {
                    panic!(#validation_error);
                }
            })
        }

        let validation_error = format!("Struct `{struct_ident}`'s #[struct_layout] failed: total size is wrong");
        validation_checks.push(quote!{
            if ::std::mem::size_of::<#struct_ident>() != #struct_size {
                panic!(#validation_error);
            }
        });

        quote! {
            impl #struct_ident {
                #[doc(hidden)]
                const __VALIDATED: bool = {
                    #(#validation_checks)*

                    true
                };

                #[doc(hidden)]
                fn __validate() -> bool { Self::__VALIDATED }
            }
        }
    };

    let constructor = {
        let struct_ident = &input.ident;

        let constructor_parameters = old_fields.iter().enumerate().map(|(i, f)| {
            let field_name = Ident::new(&field_name(i, f), Span::call_site());
            let field_type = &f.ty;

            quote! {
                #field_name: #field_type
            }
        });

        let field_inits = old_fields.iter().enumerate().map(|(i, f)| {
            let field_name = Ident::new(&field_name(i, f), Span::call_site());
            let padding_name = format_ident!("__padding_{i}");

            quote! {
                #padding_name: ::core::mem::MaybeUninit::uninit(),
                #field_name
            }
        }).chain(std::iter::once({
            let padding_name = format_ident!("__padding_{}", old_fields.len());

            quote! {
                #padding_name: ::core::mem::MaybeUninit::uninit()
            }
        }));

        quote! {
            impl #struct_ident {
                pub const fn new(#(#constructor_parameters),*) -> Self {
                    Self {
                        #(#field_inits),*
                    }
                }
            }
        }
    };

    let mut new_fields = Vec::new();

    let end_padding = {
        let mut checks = Vec::new();
        let struct_size = struct_parameters.size;
        let struct_size_pretty = if let Some(size_string) = &struct_parameters.size_string {
            format!("{size_string} = {struct_size}")
        } else {
            format!("{struct_size}")
        };

        for (i, field) in old_fields.iter().enumerate() {
            let this_field_name = field_name(i, field);
            let this_field_type = &field.ty;

            let alignment_check_error = format!("Struct can not be padded to size `{struct_size_pretty}` because this is not a multiple of the alignment of the struct, due to the alignment of field `{this_field_name}`");
            checks.push(quote!{
                if #struct_size % ::std::mem::align_of::<#this_field_type>() != 0 {
                    panic!(#alignment_check_error);
                }
            });
        }

        if let Some(struct_align) = struct_representation.align {
            let alignment_check_error = format!("Struct can not be padded to size `{struct_size_pretty}` because this is not a multiple of the alignment of the struct specified via repr(align)");
            checks.push(quote!{
                if #struct_size % #struct_align != 0 {
                    panic!(#alignment_check_error);
                }
            });
        }

        if let Some(last_field) = field_parameters.last() {
            let last_field_offset = last_field.offset;
            let last_field_type = &old_fields.iter().last().unwrap().ty;

            let last_overlap_check_error = format!("Struct can not be padded to size `{struct_size_pretty}` because of overlap with last field");
            checks.push(quote! {
                if ::std::mem::size_of::<#last_field_type>() + #last_field_offset > #struct_size {
                    panic!(#last_overlap_check_error);
                }
            });
        }

        let padding_size_expr = if let Some(last_field) = field_parameters.last() {
            let last_field_offset = last_field.offset;
            let last_field_type = &old_fields.iter().last().unwrap().ty;

            quote!( #struct_size - ::std::mem::size_of::<#last_field_type>() - #last_field_offset )
        } else {
            quote!( #struct_size )
        };

        let padding_full_type = quote! {
            ::core::mem::MaybeUninit<[u8; {
                #(#checks)*

                #padding_size_expr
            }]>
        };

        if named {
            let padding_name = format_ident!("__padding_{}", old_fields.len());

            parse_quote! {
                #[doc(hidden)]
                #padding_name: #padding_full_type
            }
        } else {
            parse_quote! {
                #[doc(hidden)]
                #padding_full_type
            }
        }
    };

    let mut previous_field_type = None;
    for (i, field) in old_fields.into_iter().enumerate() {
        let this_field = &field_parameters[i];
        let this_field_offset = this_field.offset;
        let this_field_name = field_name(i, &field);
        let this_field_type = &field.ty;
        let this_field_offset_pretty = if let Some(offset_string) = &this_field.offset_string {
            format!("{offset_string} = {this_field_offset}")
        } else {
            format!("{this_field_offset}")
        };

        let alignment_check_error = format!("Field `{this_field_name}` can not be placed at an offset of `{this_field_offset_pretty}` because of alignment miss match");
        let alignment_check = quote! {
            if #this_field_offset % ::std::mem::align_of::<#this_field_type>() != 0 {
                panic!(#alignment_check_error);
            }
        };

        let previous_overlap_check = (i > 0).then(|| {
            let previous_field = &field_parameters[i - 1];
            let previous_field_offset = previous_field.offset;
            let previous_field_type = previous_field_type.as_ref().unwrap();

            let previous_overlap_check_error = format!("Field `{this_field_name}` can not be placed at an offset of `{this_field_offset_pretty}` because of overlap with previous field");
            quote! {
                if ::std::mem::size_of::<#previous_field_type>() + #previous_field_offset > #this_field_offset {
                    panic!(#previous_overlap_check_error);
                }
            }
        });

        let padding_size_expr = if i > 0 {
            let previous_field = &field_parameters[i - 1];
            let previous_field_offset = previous_field.offset;
            let previous_field_type = previous_field_type.as_ref().unwrap();

            quote!( #this_field_offset - ::std::mem::size_of::<#previous_field_type>() - #previous_field_offset )
        } else {
            quote!( #this_field_offset )
        };

        let padding_full_type = if let Some(previous_overlap_check) = previous_overlap_check {
            quote! {
                ::core::mem::MaybeUninit<[u8; {
                    #alignment_check

                    #previous_overlap_check

                    #padding_size_expr
                }]>
            }
        } else {
            quote! {
                ::core::mem::MaybeUninit<[u8; {
                    #alignment_check

                    #padding_size_expr
                }]>
            }
        };

        if named {
            let padding_name = format_ident!("__padding_{i}");

            new_fields.push(parse_quote! {
                #[doc(hidden)]
                #padding_name: #padding_full_type
            });
        } else {
            new_fields.push(parse_quote! {
                #[doc(hidden)]
                #padding_full_type
            });
        }

        previous_field_type = Some(this_field_type.clone());
        new_fields.push(field);
    }

    new_fields.push(end_padding);

    input.fields = if named {
        Fields::Named(FieldsNamed {
            brace_token: Default::default(),
            named: Punctuated::from_iter(new_fields),
        })
    } else {
        Fields::Unnamed(FieldsUnnamed {
            paren_token: Default::default(),
            unnamed: Punctuated::from_iter(new_fields),
        })
    };

    let result = quote! {
        #input

        #constructor

        #validation
    };

    Ok(result.into())
}

fn field_name(i: usize, field: &Field) -> String {
    field.ident.as_ref().map_or_else(|| format!(".{i}"), |i| i.to_string())
}

struct Representation {
    align: Option<usize>,
}

fn validate_representation(input: &mut ItemStruct) -> Result<Representation, Error> {
    let mut repr_c = false;
    let mut repr_align = None;
    for attr in &input.attrs {
        if attr.path().is_ident("repr") {
            attr.parse_nested_meta(|meta| {
                // #[repr(C)]
                if meta.path.is_ident("C") {
                    repr_c = true;
                    return Ok(());
                }

                // #[repr(align(N))]
                if meta.path.is_ident("align") {
                    let content;
                    parenthesized!(content in meta.input);
                    let lit: LitInt = content.parse()?;
                    let n: usize = lit.base10_parse()?;
                    repr_align = Some(n);
                    return Ok(());
                }

                return Err(Error::new(attr.span(), "Only repr(C) and repr(align(N)) are supported, and repr(C) will be added if not present"));
            })?;
        }
    }

    if !repr_c {
        let repr_c = Attribute {
            pound_token: Default::default(),
            style: AttrStyle::Outer,
            bracket_token: Default::default(),
            meta: parse_quote!(repr(C)),
        };
        input.attrs.push(repr_c);
    }

    Ok(Representation {
        align: repr_align,
    })
}

fn strip_field_parameters(fields: &mut Fields) -> Result<Vec<FieldLevelParameters>, Vec<Error>> {
    let mut field_parameters = Vec::new();
    let mut errors = Vec::new();
    for field in fields.iter_mut() {
        let layout_attributes = field.attrs.iter().enumerate().filter(|(_, attr)| {
            attr.path().is_ident("layout")
        }).collect::<Vec<_>>();

        if layout_attributes.len() != 1 {
            errors.push(Error::new(field.span(), "Every field requires exactly 1 #[layout(offset = <...>, ...)] attribute"));
            for i in layout_attributes.into_iter().rev().map(|(i, _)| i).collect::<Vec<_>>() {
                field.attrs.remove(i);
            }
        } else {
            let (i, attribute) = layout_attributes[0];
            match attribute.parse_args_with(Punctuated::<MetaNameValue, Token![,]>::parse_terminated) {
                Ok(args) => {
                    match parse_field_level_parameters(args) {
                        Ok(parameters) => field_parameters.push(parameters),
                        Err(e) => errors.push(e)
                    }
                }
                Err(e) => errors.push(e)
            }
            field.attrs.remove(i);
        }
    }

    if errors.len() > 0 {
        Err(errors)
    } else {
        Ok(field_parameters)
    }
}

struct StructLevelParameters {
    size: usize,
    // If size was specified in non base10, then this string will be how it was written
    size_string: Option<String>,
}

fn parse_struct_level_parameters(args: Punctuated::<MetaNameValue, Token![,]>) -> Result<StructLevelParameters, Error> {
    let mut size = None;
    let mut size_string = None;
    for option in args.iter() {
        let ident = option.path.require_ident()?;

        match ident.to_string().to_lowercase().as_str() {
            "size" => {
                if size.is_some() {
                    return Err(Error::new(ident.span(), "Repeated option"));
                }

                let Expr::Lit(lit) = &option.value else {
                    return Err(Error::new(option.span(), "`size` option must be of the form: `size = <integer literal>`"));
                };

                let Lit::Int(lit_int) = &lit.lit else {
                    return Err(Error::new(option.span(), "`size` option must be of the form: `size = <integer literal>`"));
                };

                let value = lit_int.base10_parse::<usize>()?;
                let value_string = lit_int.to_string();
                let base10_string = lit_int.base10_digits();

                size = Some(value);
                if &value_string != &base10_string {
                    size_string = Some(value_string);
                }
            }
            _ => {
                return Err(Error::new(ident.span(), "Unsupported option"));
            }
        }
    }

    let Some(size) = size else {
        return Err(Error::new(args.span(), "`size` option is required, like: #[struct_layout(size = 32)]"));
    };

    Ok(StructLevelParameters {
        size,
        size_string,
    })
}

struct FieldLevelParameters {
    offset: usize,
    // If offset was specified in non base10, then this string will be how it was written
    offset_string: Option<String>,
}

fn parse_field_level_parameters(args: Punctuated::<MetaNameValue, Token![,]>) -> Result<FieldLevelParameters, Error> {
    let mut offset = None;
    let mut offset_string = None;
    for option in args.iter() {
        let ident = option.path.require_ident()?;

        match ident.to_string().to_lowercase().as_str() {
            "offset" => {
                if offset.is_some() {
                    return Err(Error::new(ident.span(), "Repeated option"));
                }

                let Expr::Lit(lit) = &option.value else {
                    return Err(Error::new(option.span(), "`offset` option must be of the form: `offset = <integer literal>`"));
                };

                let Lit::Int(lit_int) = &lit.lit else {
                    return Err(Error::new(option.span(), "`offset` option must be of the form: `offset = <integer literal>`"));
                };

                let value = lit_int.base10_parse::<usize>()?;
                let value_string = lit_int.to_string();
                let base10_string = lit_int.base10_digits();

                offset = Some(value);
                if &value_string != &base10_string {
                    offset_string = Some(value_string);
                }
            }
            _ => {
                return Err(Error::new(ident.span(), "Unsupported option"));
            }
        }
    }

    let Some(offset) = offset else {
        return Err(Error::new(args.span(), "`offset` option is required, like: #[layout(offset = 32)]"));
    };

    Ok(FieldLevelParameters {
        offset,
        offset_string,
    })
}