package io.github.pathgao.openride.plugin;

/**
 * 配件联动事件，字段和编号与 event.proto 的 RideEvent 一一对应（PROTOCOL §13.14）：
 * type 取 RideEventType，side 取 Side，zone 取 ZoneKind，level 的含义随 type。
 */
parcelable PluginRideEvent {
    int seq;
    int type;
    boolean active;
    int side;
    int distanceM;
    int level;
    int zone;
}
