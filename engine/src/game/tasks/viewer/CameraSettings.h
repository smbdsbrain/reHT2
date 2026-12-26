#pragma once
#include "core/config/Section.h"

// Камеры: группа camera файла config/settings.json
struct CameraSettings : config::Section<CameraSettings, config::Scope::User> {
    // Значения оригинала
    static constexpr double kOriginalChaseSmoothing   = 0.85;
    static constexpr double kOriginalChaseRotateSpeed = 1.0471975511965976;

    // Доля прошлой позы внешней камеры, остающаяся за 0.1 с; 1 и выше замораживает камеру
    CONFIG_FIELD(double, chaseSmoothing, 0.65, ::config::Meta{}.WithMin(0.0).WithMax(0.99).WithLabel("Отставание внешней камеры").WithTooltip("Насколько внешняя камера отстаёт от машины: 0 - жёстко за машиной, больше - плавнее и дальше отстаёт. В оригинале 0.85").WithFormat("%.2f"))
    CONFIG_FIELD(double, chaseRotateSpeed, 0.7, ::config::Meta{}.WithMin(0.0).WithMax(10.0).WithLabel("Поворот внешней камеры, рад/с").WithTooltip("Скорость поворота внешней камеры клавишами. В оригинале 1.05 (60 градусов в секунду)").WithFormat("%.2f").WithSliderMax(3.0))
    // Зум клавишами в кабине меняет и обзор модели кабины, пределы - config/dev/cabview.json;
    // выключено - только мир за стеклом, пределы оригинала
    CONFIG_FIELD(bool, cabZoom, true, ::config::Meta{}.WithLabel("Зум в кабине приближает и саму кабину").WithTooltip("Клавиши зума в кабине (Home и End) приближают и отдаляют кабину вместе с миром за стеклом, пределы шире. Выключено - как в оригинале: зум меняет только мир за стеклом"))
    // Глаз водителя высокой кабины - в точке наблюдателя из техданных; выключено - опущен
    // до 1 м ниже вместе с базовой матрицей зеркал
    CONFIG_FIELD(bool, highCabinEye, true, ::config::Meta{}.WithLabel("Глаз в высокой кабине на месте водителя").WithTooltip("У высоких кабин вид из кабины - с высоты водителя из техданных машины. Выключено - как в оригинале: глаз опущен до 1 м ниже, вид слишком низкий"))
    CONFIG_FIELD(bool, trailerFraming, true, ::config::Meta{}.WithLabel("Камера охватывает автопоезд").WithTooltip("С полуприцепом внешняя камера отходит за его конец и поднимается над крышей, дорогу впереди видно поверх прицепа; дистанция зума своя без прицепа и с прицепом. Выключено - как в оригинале: камера на дистанции зума от кабины, над прицепом"))
};

extern CameraSettings& gCameraSettings;
