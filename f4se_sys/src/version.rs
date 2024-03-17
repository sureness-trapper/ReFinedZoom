use std::fmt::{Display, Formatter};

#[repr(transparent)]
#[derive(Copy, Clone, Ord, PartialOrd, Eq, PartialEq, Hash)]
pub struct Version(u32);

impl Version {
    pub const fn new(major: u8, minor: u8, build: u16, sub: u8) -> Self {
        debug_assert!(build <= 0xFFF, "Make version build number is: 0xFFF");
        debug_assert!(sub <= 0xF, "Make version sub build number is: 0xF");

        let inner
            = ((major as u32) << 24) // 8 bits for major
            | ((minor as u32) << 16) // 8 bits for minor
            | ((build as u32 & 0xFFF) << 4) // 12 bits for build
            | ((sub as u32) & 0xF); // 4 bits for sub

        Self(inner)
    }

    pub fn major(&self) -> u8 {
        (self.0 >> 24) as u8
    }

    pub fn minor(&self) -> u8 {
        (self.0 >> 16) as u8
    }

    pub fn build(&self) -> u16 {
        ((self.0 >> 4) & 0xFFF) as u16
    }

    pub fn sub(&self) -> u8 {
        (self.0 & 0xF) as u8
    }
}

impl Display for Version {
    fn fmt(&self, f: &mut Formatter<'_>) -> std::fmt::Result {
        if self.sub() == 0 {
            write!(f, "{}.{}.{}", self.major(), self.minor(), self.build())
        } else {
            write!(f, "{}.{}.{}.{}", self.major(), self.minor(), self.build(), self.sub())
        }
    }
}