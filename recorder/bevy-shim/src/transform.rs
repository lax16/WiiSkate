//! Bevy's `Transform` (bevy_transform 0.18), the parts the simulation uses.
use glam::{Affine3A, Mat3, Mat4, Quat, Vec3};

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Transform {
    pub translation: Vec3,
    pub rotation: Quat,
    pub scale: Vec3,
}

impl Default for Transform {
    fn default() -> Self {
        Self::IDENTITY
    }
}

impl Transform {
    pub const IDENTITY: Self = Transform { translation: Vec3::ZERO, rotation: Quat::IDENTITY, scale: Vec3::ONE };

    pub const fn from_xyz(x: f32, y: f32, z: f32) -> Self {
        Self::from_translation(Vec3::new(x, y, z))
    }
    pub fn from_matrix(world_from_local: Mat4) -> Self {
        let (scale, rotation, translation) = world_from_local.to_scale_rotation_translation();
        Transform { translation, rotation, scale }
    }
    pub const fn from_translation(translation: Vec3) -> Self {
        Transform { translation, ..Self::IDENTITY }
    }
    pub const fn from_rotation(rotation: Quat) -> Self {
        Transform { rotation, ..Self::IDENTITY }
    }
    pub const fn from_scale(scale: Vec3) -> Self {
        Transform { scale, ..Self::IDENTITY }
    }
    pub const fn with_translation(mut self, translation: Vec3) -> Self {
        self.translation = translation;
        self
    }
    pub const fn with_rotation(mut self, rotation: Quat) -> Self {
        self.rotation = rotation;
        self
    }
    pub const fn with_scale(mut self, scale: Vec3) -> Self {
        self.scale = scale;
        self
    }
    pub fn to_matrix(&self) -> Mat4 {
        Mat4::from_scale_rotation_translation(self.scale, self.rotation, self.translation)
    }
    pub fn compute_matrix(&self) -> Mat4 {
        self.to_matrix()
    }
    pub fn compute_affine(&self) -> Affine3A {
        Affine3A::from_scale_rotation_translation(self.scale, self.rotation, self.translation)
    }
    pub fn local_x(&self) -> Vec3 {
        self.rotation * Vec3::X
    }
    pub fn local_y(&self) -> Vec3 {
        self.rotation * Vec3::Y
    }
    pub fn local_z(&self) -> Vec3 {
        self.rotation * Vec3::Z
    }
    pub fn forward(&self) -> Vec3 {
        -self.local_z()
    }
    pub fn back(&self) -> Vec3 {
        self.local_z()
    }
    pub fn up(&self) -> Vec3 {
        self.local_y()
    }
    pub fn right(&self) -> Vec3 {
        self.local_x()
    }
    pub fn rotate(&mut self, rotation: Quat) {
        self.rotation = rotation * self.rotation;
    }
    pub fn look_to(&mut self, direction: Vec3, up: Vec3) {
        let back = -direction.try_normalize().unwrap_or(Vec3::NEG_Z);
        let up = up.try_normalize().unwrap_or(Vec3::Y);
        let right = up.cross(back).try_normalize().unwrap_or_else(|| up.any_orthonormal_vector());
        let up = back.cross(right);
        self.rotation = Quat::from_mat3(&Mat3::from_cols(right, up, back));
    }
    pub fn look_at(&mut self, target: Vec3, up: Vec3) {
        self.look_to(target - self.translation, up);
    }
    pub fn looking_at(mut self, target: Vec3, up: Vec3) -> Self {
        self.look_at(target, up);
        self
    }
    pub fn mul_transform(&self, transform: Transform) -> Self {
        Transform {
            translation: self.transform_point(transform.translation),
            rotation: self.rotation * transform.rotation,
            scale: self.scale * transform.scale,
        }
    }
    pub fn transform_point(&self, mut point: Vec3) -> Vec3 {
        point = self.scale * point;
        point = self.rotation * point;
        point + self.translation
    }
}

impl std::ops::Mul<Transform> for Transform {
    type Output = Transform;
    fn mul(self, transform: Transform) -> Self::Output {
        self.mul_transform(transform)
    }
}

impl std::ops::Mul<Vec3> for Transform {
    type Output = Vec3;
    fn mul(self, value: Vec3) -> Self::Output {
        self.transform_point(value)
    }
}
