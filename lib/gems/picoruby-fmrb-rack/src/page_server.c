// The browser build's listening "socket" for the Web apps (doc/rack_server
// N11b): a request for <the page's folder>webapp/<port>/... is caught by the
// page's Service Worker (wasm/web/sw.js), handed to the page as the bytes of
// an HTTP/1.1 request (wasm/web/webapps.js) and queued for the port. The
// app's HTTPServer takes it through FmrbRack::PageServer (mrblib) as if it
// had come over TCP, and what it writes back is the HTTP answer the page
// gives the Service Worker.
//
// Everything here runs on the page's thread (MAIN_THREAD_EM_ASM), as
// FmrbNet.request does (picoruby-fmrb-kernel's ports/esp32/net.c says why):
// an app's task is a Worker, and the queue is the page's. The JavaScript is
// ES5-shaped and every object literal wrapped in parentheses for the same
// reasons given there. Other builds define nothing here.

#include <mruby.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <mruby/string.h>

// 1 when the port is now this app's (tag), 0 when another live one has it.
// The table is webapps.js's; made here too in case the app runs first.
static int page_listen_js(int port, int tag)
{
    return MAIN_THREAD_EM_ASM_INT({
        if (!globalThis.__fmrbRack) { globalThis.__fmrbRack = ({ next: 1, servers: new Map(), conns: new Map() }); }
        var t = globalThis.__fmrbRack;
        var s = t.servers.get($0);
        var now = Date.now();
        // a server whose app has not asked for 5 s is gone (its VM ended
        // without closing it)
        if (s && s.tag !== $1 && now - s.seen < 5000) { return 0; }
        if (s && s.tag !== $1 && t.dropServer) { t.dropServer($0); }
        t.servers.set($0, ({ tag: $1, queue: (s && s.tag === $1) ? s.queue : [], seen: now }));
        return 1;
    }, port, tag);
}

static void page_unlisten_js(int port, int tag)
{
    MAIN_THREAD_EM_ASM({
        var t = globalThis.__fmrbRack;
        var s = t ? t.servers.get($0) : null;
        if (!s || s.tag !== $1) { return; }
        if (t.dropServer) { t.dropServer($0); } else { t.servers["delete"]($0); }
    }, port, tag);
}

// The next request's connection id, 0 when none waits, -1 when the port is
// no longer this app's
static int page_accept_js(int port, int tag)
{
    return MAIN_THREAD_EM_ASM_INT({
        var t = globalThis.__fmrbRack;
        var s = t ? t.servers.get($0) : null;
        if (!s || s.tag !== $1) { return -1; }
        s.seen = Date.now();
        var c = s.queue.shift();
        if (!c) { return 0; }
        c.taken = Date.now();
        return c.id;
    }, port, tag);
}

// The bytes of the request not read yet, -1 for no such connection
static int page_req_len_js(int id)
{
    return MAIN_THREAD_EM_ASM_INT({
        var t = globalThis.__fmrbRack;
        var c = t ? t.conns.get($0) : null;
        if (!c) { return -1; }
        return c.req ? c.req.length : 0;
    }, id);
}

static void page_req_copy_js(int id, char *dst, int len)
{
    MAIN_THREAD_EM_ASM({
        var t = globalThis.__fmrbRack;
        var c = t ? t.conns.get($0) : null;
        if (!c || !c.req) { return; }
        HEAPU8.set(c.req.subarray(0, $2), $1);
        c.req = null;
    }, id, dst, len);
}

static int page_write_js(int id, const char *src, int len)
{
    return MAIN_THREAD_EM_ASM_INT({
        var t = globalThis.__fmrbRack;
        var c = t ? t.conns.get($0) : null;
        if (!c) { return -1; }
        c.out.push(HEAPU8.slice($1, $1 + $2));
        return $2;
    }, id, src, len);
}

static void page_close_js(int id)
{
    MAIN_THREAD_EM_ASM({
        var t = globalThis.__fmrbRack;
        var c = t ? t.conns.get($0) : null;
        if (!c) { return; }
        t.conns["delete"]($0);
        if (c.done) { c.done(); }
    }, id);
}

static int page_url_len_js(int port, int script)
{
    return MAIN_THREAD_EM_ASM_INT({
        var dir = location.pathname.replace(/[^\/]*$/, "");
        var s = ($1 ? "" : location.origin) + dir + "webapp/" + $0 + ($1 ? "" : "/");
        return lengthBytesUTF8(s);
    }, port, script);
}

static void page_url_copy_js(int port, int script, char *dst, int len)
{
    MAIN_THREAD_EM_ASM({
        var dir = location.pathname.replace(/[^\/]*$/, "");
        var s = ($1 ? "" : location.origin) + dir + "webapp/" + $0 + ($1 ? "" : "/");
        stringToUTF8(s, $2, $3 + 1);
    }, port, script, dst, len);
}

// 1 when a tab was opened, 0 when the browser refused (the page then shows
// the link to click instead)
static int page_open_js(const char *url)
{
    return MAIN_THREAD_EM_ASM_INT({
        var u = UTF8ToString($0);
        var t = globalThis.__fmrbRack;
        if (t && t.open) { return t.open(u) ? 1 : 0; }
        var w = window.open(u, "_blank");
        return w ? 1 : 0;
    }, url);
}

// FmrbRack._page_listen(port, tag) -> true, or false when the port is taken
static mrb_value m_listen(mrb_state *mrb, mrb_value self)
{
    mrb_int port, tag;
    mrb_get_args(mrb, "ii", &port, &tag);
    return mrb_bool_value(page_listen_js((int)port, (int)tag) == 1);
}

static mrb_value m_unlisten(mrb_state *mrb, mrb_value self)
{
    mrb_int port, tag;
    mrb_get_args(mrb, "ii", &port, &tag);
    page_unlisten_js((int)port, (int)tag);
    return mrb_nil_value();
}

// FmrbRack._page_accept(port, tag) -> connection id, 0 (none), -1 (lost)
static mrb_value m_accept(mrb_state *mrb, mrb_value self)
{
    mrb_int port, tag;
    mrb_get_args(mrb, "ii", &port, &tag);
    return mrb_fixnum_value(page_accept_js((int)port, (int)tag));
}

// FmrbRack._page_read(id) -> the request's bytes (once), "" after, nil for
// no such connection
static mrb_value m_read(mrb_state *mrb, mrb_value self)
{
    mrb_int id;
    mrb_get_args(mrb, "i", &id);
    int len = page_req_len_js((int)id);
    if (len < 0) {
        return mrb_nil_value();
    }
    mrb_value s = mrb_str_new(mrb, NULL, len);
    if (len > 0) {
        page_req_copy_js((int)id, RSTRING_PTR(s), len);
    }
    return s;
}

// FmrbRack._page_write(id, str) -> bytes taken, -1 for no such connection
static mrb_value m_write(mrb_state *mrb, mrb_value self)
{
    mrb_int id;
    mrb_value s;
    mrb_get_args(mrb, "iS", &id, &s);
    if (RSTRING_LEN(s) == 0) {
        return mrb_fixnum_value(0);
    }
    return mrb_fixnum_value(page_write_js((int)id, RSTRING_PTR(s), (int)RSTRING_LEN(s)));
}

static mrb_value m_close(mrb_state *mrb, mrb_value self)
{
    mrb_int id;
    mrb_get_args(mrb, "i", &id);
    page_close_js((int)id);
    return mrb_nil_value();
}

// FmrbRack._page_url(port, script_name_only) -> the URL a tab opens
// ("http://host/dir/webapp/8080/"), or the SCRIPT_NAME of the app's
// requests ("/dir/webapp/8080")
static mrb_value m_url(mrb_state *mrb, mrb_value self)
{
    mrb_int port;
    mrb_bool script = FALSE;
    mrb_get_args(mrb, "i|b", &port, &script);
    int len = page_url_len_js((int)port, script ? 1 : 0);
    // a String keeps a byte for the NUL after its length, which
    // stringToUTF8 writes
    mrb_value s = mrb_str_new(mrb, NULL, len);
    page_url_copy_js((int)port, script ? 1 : 0, RSTRING_PTR(s), len);
    return s;
}

static mrb_value m_open(mrb_state *mrb, mrb_value self)
{
    const char *url;
    mrb_get_args(mrb, "z", &url);
    return mrb_bool_value(page_open_js(url) == 1);
}

void mrb_picoruby_fmrb_rack_gem_init(mrb_state *mrb)
{
    struct RClass *m = mrb_define_module(mrb, "FmrbRack");
    mrb_define_module_function(mrb, m, "_page_listen", m_listen, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, m, "_page_unlisten", m_unlisten, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, m, "_page_accept", m_accept, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, m, "_page_read", m_read, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "_page_write", m_write, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, m, "_page_close", m_close, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "_page_url", m_url, MRB_ARGS_ARG(1, 1));
    mrb_define_module_function(mrb, m, "_page_open", m_open, MRB_ARGS_REQ(1));
}

#else

void mrb_picoruby_fmrb_rack_gem_init(mrb_state *mrb)
{
    (void)mrb;
}

#endif

void mrb_picoruby_fmrb_rack_gem_final(mrb_state *mrb)
{
    (void)mrb;
}
