package io.github.pathgao.openride.plugin;

import io.github.pathgao.openride.plugin.PluginRideEvent;

/** App 回调插件。oneway：App 不等插件处理完。 */
oneway interface IOpenRidePluginListener {
    /** 注册后马上回调一次当前状态，之后码表连上、断开时各一次 */
    void onConnection(boolean connected);
    /** 码表对 alert 的最终回复，code 取 ResultCode 的编号（OK、RATE_LIMITED 等） */
    void onAlertResult(int alertId, int code);
    /** 注册时 rideEventMask 里选了的事件类型才回调 */
    void onRideEvent(in PluginRideEvent event);
}
