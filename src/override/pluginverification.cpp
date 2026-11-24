// QPluginLoader scans the plugin *file* for this string before dlopen()ing it, so the
// override plugin must carry the same verification data as the original
// (Qt 4.7.4 on Harmattan: buildkey "armv6 linux g++-4 full-config").
static const char qt_plugin_verification_data[] =
    "pattern=QT_PLUGIN_VERIFICATION_DATA\n"
    "version=4.7.4\n"
    "debug=false\n"
    "buildkey=armv6 linux g++-4 full-config";

extern "C" __attribute__((visibility("default")))
const char *qt_plugin_query_verification_data()
{
    return qt_plugin_verification_data;
}
