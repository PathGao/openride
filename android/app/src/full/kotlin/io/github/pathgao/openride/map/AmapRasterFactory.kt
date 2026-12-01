package io.github.pathgao.openride.map

import android.content.Context

fun createAmapRaster(ctx: Context, width: Int, height: Int): AmapRaster? = VirtualDisplayAmap(ctx, width, height)
