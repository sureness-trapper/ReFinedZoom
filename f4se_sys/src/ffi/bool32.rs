#[repr(transparent)]
#[derive(Copy, Clone)]
pub struct Bool32(u32);

impl Bool32 {
    pub fn new(v: bool) -> Self {
        Self(if v { 1 } else { 0 })
    }

    pub fn is_true(&self) -> bool {
        self.0 != 0
    }

    pub fn is_false(&self) -> bool {
        self.0 == 0
    }
}

impl From<bool> for Bool32 {
    fn from(value: bool) -> Self {
        Bool32::new(value)
    }
}

impl Into<bool> for Bool32 {
    fn into(self) -> bool {
        self.is_true()
    }
}