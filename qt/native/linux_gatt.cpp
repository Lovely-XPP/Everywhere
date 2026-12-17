// BlueZ GATT 外设。每个手机和特征均有独立的通知文件描述符，确认只来自同一台手机。
#include <gio/gio.h>
#include <glib-unix.h>
#include <sys/socket.h>
#include <unistd.h>
#include <iostream>
#include <sstream>
#include <string>
#include <map>
#include <vector>
using namespace std;

namespace {
constexpr auto base = "/org/everywhere/gatt";
constexpr auto service = "/org/everywhere/gatt/service0";
constexpr auto advert = "/org/everywhere/advertisement";
constexpr auto bluez = "org.bluez";
constexpr auto manager = "org.freedesktop.DBus.ObjectManager";
constexpr auto gatt = "org.bluez.GattManager1";
constexpr auto advertising = "org.bluez.LEAdvertisingManager1";
struct Field { string path, name, uuid, methods; vector<string> flags; };
struct Peer { int fd, capacity; guint watch; };
map<pair<string, string>, Peer> peers;
map<string, string> snapshots;
string owner, adapter, status = R"({"target":"","authenticated":false,"message":"Ready"})";
map<string, Field> fields;
GMainLoop *loop;
GDBusConnection *bus;
bool notifying = false, ok = false;
string hex(const string &data) {
    string result;
    for (unsigned char c : data) {
        const char *table = "0123456789abcdef";
        result += table[c >> 4];
        result += table[c & 15];
    }
    return result;
}
string binary(const string &value) {
    string data;
    for (size_t i = 0; i + 1 < value.size(); i += 2)
        data += char(strtol(value.substr(i, 2).c_str(), nullptr, 16));
    return data;
}
GVariant *bytes(const string &value) {
    return g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, value.data(), value.size(), 1);
}
GVariant *property(GDBusConnection *, const char *, const char *path, const char *, const char *name,
                   GError **, gpointer) {
    auto &f = fields.at(path);
    string key(name);
    if (key == "UUID") return g_variant_new_string(f.uuid.c_str());
    if (key == "Primary") return g_variant_new_boolean(true);
    if (key == "Service") return g_variant_new_object_path(service);
    if (key == "Type") return g_variant_new_string("peripheral");
    if (key == "Value") return bytes(string(1, 0));
    if (key == "NotifyAcquired") {
        for (auto &p : peers) if (p.first.second == f.uuid) return g_variant_new_boolean(true);
        return g_variant_new_boolean(false);
    }
    GVariantBuilder list;
    g_variant_builder_init(&list, G_VARIANT_TYPE("as"));
    if (key == "ServiceUUIDs") g_variant_builder_add(&list, "s", f.uuid.c_str());
    else for (auto &flag : f.flags) g_variant_builder_add(&list, "s", flag.c_str());
    return g_variant_builder_end(&list);
}
string interfaceXml(const Field &f) {
    return "<node><interface name='" + f.name + "'>" + f.methods + "</interface></node>";
}
void method(GDBusConnection *, const char *sender, const char *path, const char *, const char *member,
            GVariant *args, GDBusMethodInvocation *call, gpointer) {
    auto reject = [&] { g_dbus_method_invocation_return_dbus_error(call, "org.bluez.Error.NotPermitted", "Invalid request"); };
    if (owner != sender) return reject();
    string op(member);
    if (op == "GetManagedObjects") {
        GVariantBuilder rows;
        g_variant_builder_init(&rows, G_VARIANT_TYPE("a{oa{sa{sv}}}"));
        for (auto &[id, f] : fields) {
            if (id == base || id == advert) continue;
            auto node = g_dbus_node_info_new_for_xml(interfaceXml(f).c_str(), nullptr);
            GVariantBuilder props, interfaces;
            g_variant_builder_init(&props, G_VARIANT_TYPE_VARDICT);
            g_variant_builder_init(&interfaces, G_VARIANT_TYPE("a{sa{sv}}"));
            for (auto it = node->interfaces[0]->properties; it && *it; ++it) {
                auto name = (*it)->name;
                g_variant_builder_add(&props, "{sv}", name, property(nullptr, nullptr, id.c_str(), nullptr, name, nullptr, nullptr));
            }
            g_variant_builder_add(&interfaces, "{sa{sv}}", f.name.c_str(), &props);
            g_variant_builder_add(&rows, "{oa{sa{sv}}}", id.c_str(), &interfaces);
            g_dbus_node_info_unref(node);
        }
        return g_dbus_method_invocation_return_value(call, g_variant_new("(a{oa{sa{sv}}})", &rows));
    }
    if (op == "StartNotify" || op == "StopNotify" || op == "Release") {
        notifying = op == "StartNotify";
        return g_dbus_method_invocation_return_value(call, nullptr);
    }
    auto opts = g_variant_get_child_value(args, op == "WriteValue" ? 1 : 0);
    const char *device = nullptr;
    guint16 mtu = 0, offset = 0;
    g_variant_lookup(opts, "device", "&o", &device);
    g_variant_lookup(opts, "mtu", "q", &mtu);
    g_variant_lookup(opts, "offset", "q", &offset);
    string id = device ? hex(device) : "";
    g_variant_unref(opts);
    if (id.empty()) return reject();
    if (op == "ReadValue") {
        if (!offset) snapshots[id] = status;
        if (offset > snapshots[id].size()) return reject();
        return g_dbus_method_invocation_return_value(call, g_variant_new("(@ay)", bytes(snapshots[id].substr(offset))));
    }
    if (op == "WriteValue") {
        auto raw = g_variant_get_child_value(args, 0);
        gsize size;
        auto data = static_cast<const char *>(g_variant_get_fixed_array(raw, &size, 1));
        if (size == 5 && !offset) cout << "ACK " << id << " " << hex(string(data, size)) << endl;
        g_variant_unref(raw);
        if (size != 5 || offset) return reject();
        return g_dbus_method_invocation_return_value(call, nullptr);
    }
    int fds[2];
    if (op != "AcquireNotify" || mtu < 23 || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds))
        return reject();
    auto &peer = peers[{id, fields.at(path).uuid}];
    if (peer.watch) { g_source_remove(peer.watch); close(peer.fd); }
    peer.fd = fds[0];
    peer.capacity = mtu - 3;
    peer.watch = g_unix_fd_add(peer.fd, GIOCondition(G_IO_IN | G_IO_HUP | G_IO_ERR),
        [](int fd, GIOCondition, gpointer) -> gboolean {
            char b;
            if (recv(fd, &b, 1, 0) > 0) return G_SOURCE_CONTINUE;
            for (auto it = peers.begin(); it != peers.end(); ++it) {
                if (it->second.fd == fd) { peers.erase(it); break; }
            }
            close(fd);
            return G_SOURCE_REMOVE;
        }, nullptr);
    auto list = g_unix_fd_list_new_from_array(&fds[1], 1);
    g_dbus_method_invocation_return_value_with_unix_fd_list(call, g_variant_new("(hq)", 0, mtu), list);
    g_object_unref(list);
}
constexpr auto command = "971735a6-f422-4bb2-a924-47fb7a5385c3";
constexpr auto rmc = "221c5cf2-5e82-4bb1-ab2d-48a729b9071f";
gboolean input(GIOChannel *in, GIOCondition, gpointer) {
    char *line = nullptr;
    if (g_io_channel_read_line(in, &line, nullptr, nullptr, nullptr) != G_IO_STATUS_NORMAL) {
        g_main_loop_quit(loop);
        return G_SOURCE_REMOVE;
    }
    istringstream row(line);
    g_free(line);
    string op, id, kind, data;
    row >> op >> id >> kind >> data;
    if (op == "PEERS") {
        for (auto &[k, p] : peers)
            cout << "PEER " << k.first << (k.second == command ? " C " : " R ") << p.capacity << endl;
        cout << "END" << endl;
    } else if (op == "SEND") {
        auto it = peers.find({id, kind == "C" ? command : rmc});
        auto payload = binary(data);
        if (it == peers.end() || int(payload.size()) > it->second.capacity ||
            send(it->second.fd, payload.data(), payload.size(), MSG_NOSIGNAL) != ssize_t(payload.size()))
            cout << "ERROR peer unreachable" << endl;
    } else if (op == "STATUS") {
        status = binary(id);
        if (notifying) {
            GVariantBuilder props;
            g_variant_builder_init(&props, G_VARIANT_TYPE_VARDICT);
            g_variant_builder_add(&props, "{sv}", "Value", bytes(string(1, 0)));
            g_dbus_connection_emit_signal(bus, nullptr, (string(service) + "/char0").c_str(),
                "org.freedesktop.DBus.Properties", "PropertiesChanged",
                g_variant_new("(sa{sv}as)", "org.bluez.GattCharacteristic1", &props, nullptr), nullptr);
        }
    }
    return G_SOURCE_CONTINUE;
}
void registered(GObject *, GAsyncResult *result, gpointer phase) {
    GError *error = nullptr;
    auto reply = g_dbus_connection_call_finish(bus, result, &error);
    if (!reply) {
        cout << "ERROR " << error->message << endl;
        g_error_free(error);
        g_main_loop_quit(loop);
        return;
    }
    g_variant_unref(reply);
    if (!phase) {
        g_dbus_connection_call(bus, bluez, adapter.c_str(), advertising, "RegisterAdvertisement",
            g_variant_new("(oa{sv})", advert, nullptr), nullptr, G_DBUS_CALL_FLAGS_NONE, 10000, nullptr, registered, bus);
    } else { ok = true; cout << "READY" << endl; }
}
} // namespace
int main(int argc, char **argv) {
    if (argc != 2) return 1;
    if (string(argv[1]) == "--self-test") return 0;
    bool beacon = string(argv[1]) == "status";
    string uuid = beacon ? "8cc42c82-ac28-4f92-a5cf-4e76267234f4" : "62d42c56-03cb-4895-adb6-08b640f25f71";
    fields[base] = {base, manager, "", "<method name='GetManagedObjects'><arg direction='out' type='a{oa{sa{sv}}}'/></method>", {}};
    fields[service] = {service, "org.bluez.GattService1", uuid,
        "<property name='UUID' type='s' access='read'/><property name='Primary' type='b' access='read'/>", {}};
    fields[advert] = {advert, "org.bluez.LEAdvertisement1", uuid,
        "<property name='Type' type='s' access='read'/><property name='ServiceUUIDs' type='as' access='read'/><method name='Release'/>", {}};
    string common = "<property name='UUID' type='s' access='read'/><property name='Service' type='o' access='read'/>"
                    "<property name='Flags' type='as' access='read'/>";
    auto add = [&](int n, string id, string methods, vector<string> flags) {
        string path = string(service) + "/char" + to_string(n);
        fields[path] = {path, "org.bluez.GattCharacteristic1", id, common + methods, flags};
    };
    if (beacon) {
        add(0, "18a6b6aa-4113-477e-8c1c-4bb5c977aa26",
            "<property name='Value' type='ay' access='read'/><method name='ReadValue'><arg type='a{sv}'/>"
            "<arg direction='out' type='ay'/></method><method name='StartNotify'/><method name='StopNotify'/>",
            {"read", "encrypt-read", "notify"});
    } else {
        string acquire = "<property name='NotifyAcquired' type='b' access='read'/><method name='AcquireNotify'>"
                         "<arg type='a{sv}'/><arg direction='out' type='h'/><arg direction='out' type='q'/></method>";
        for (int i : {0, 1}) add(i, i ? rmc : command, acquire, {"indicate", "notify", "encrypt-read"});
        add(2, "2244d789-b54f-4736-afa4-e98e7c54118c",
            "<method name='WriteValue'><arg type='ay'/><arg type='a{sv}'/></method>", {"write", "encrypt-write"});
    }
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr);
    if (!bus) return 1;
    auto who = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "GetNameOwner", g_variant_new("(s)", bluez), nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, nullptr);
    if (!who) return 1;
    const char *unique;
    g_variant_get(who, "(&s)", &unique);
    owner = unique;
    g_variant_unref(who);
    auto result = g_dbus_connection_call_sync(bus, bluez, "/", manager, "GetManagedObjects", nullptr, nullptr,
                                              G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, nullptr);
    if (!result) return 1;
    auto objects = g_variant_get_child_value(result, 0);
    GVariantIter it;
    g_variant_iter_init(&it, objects);
    const char *path;
    GVariant *interfaces;
    while (g_variant_iter_next(&it, "{&o@a{sa{sv}}}", &path, &interfaces)) {
        auto a = g_variant_lookup_value(interfaces, gatt, nullptr);
        auto b = g_variant_lookup_value(interfaces, advertising, nullptr);
        auto c = g_variant_lookup_value(interfaces, "org.bluez.Adapter1", nullptr);
        gboolean powered = false;
        if (a && b && c && g_variant_lookup(c, "Powered", "b", &powered) && powered) adapter = path;
        if (a) g_variant_unref(a);
        if (b) g_variant_unref(b);
        if (c) g_variant_unref(c);
        g_variant_unref(interfaces);
        if (!adapter.empty()) break;
    }
    g_variant_unref(objects);
    g_variant_unref(result);
    if (adapter.empty()) return 1;
    static const GDBusInterfaceVTable callbacks = {method, property, nullptr, {}};
    for (auto &[id, f] : fields) {
        auto node = g_dbus_node_info_new_for_xml(interfaceXml(f).c_str(), nullptr);
        if (!node || !g_dbus_connection_register_object(bus, id.c_str(), node->interfaces[0], &callbacks, nullptr, nullptr, nullptr))
            return 1;
        g_dbus_node_info_unref(node);
    }
    loop = g_main_loop_new(nullptr, false);
    auto in = g_io_channel_unix_new(0);
    g_io_add_watch(in, GIOCondition(G_IO_IN | G_IO_HUP), input, nullptr);
    g_dbus_connection_call(bus, bluez, adapter.c_str(), gatt, "RegisterApplication",
        g_variant_new("(oa{sv})", base, nullptr), nullptr, G_DBUS_CALL_FLAGS_NONE, 10000, nullptr, registered, nullptr);
    g_main_loop_run(loop);
    return ok ? 0 : 1;
}
