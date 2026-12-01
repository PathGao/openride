package io.github.pathgao.openride.plugin;

/** 一个自定义数据格的当前值，对应 ext.proto 的 CustomField（source_id 由 App 按调用方包名填，不在这里）。 */
parcelable PluginField {
    /** 插件内唯一，[a-z0-9_]{1,24}。不合规的整批拒绝，不截断 */
    String key;
    /** 格子标题，UTF-8 超过 36 字节时截断 */
    String label;
    /** 0 = 整数 intValue，1 = 小数 floatValue，2 = 文字 textValue */
    int kind;
    long intValue;
    double floatValue;
    String textValue;
    int decimals;
    String unit;
    /** 超时未更新码表显示 "--"；0 = 默认 10 秒 */
    int ttlS;
}
