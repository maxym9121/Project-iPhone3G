#![feature(no_core, rustc_attrs)]
#![no_core]
#[rustc_builtin_macro]
macro_rules! global_asm { () => {} }
global_asm!(".text\n.arm\n.globl _probe\n_probe:\nrev r0,r0\nbx lr");
