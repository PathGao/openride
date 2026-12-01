package io.github.pathgao.openride.core.map

import io.github.pathgao.openride.link.ColorScheme

/**
 * ANDROID 7.1「夜间切换」：高德图的日夜跟码表此刻的配色走（DeviceStatus.color_scheme_now），手机不另算日出日落。
 * 码表报 AUTO（没有这个字段）时按设置的配色，设置也是自动就出白天图。
 */
fun mapNight(now: ColorScheme?, setting: ColorScheme?): Boolean = when (now) {
    ColorScheme.COLOR_SCHEME_NIGHT -> true
    ColorScheme.COLOR_SCHEME_DAY -> false
    else -> setting == ColorScheme.COLOR_SCHEME_NIGHT
}
