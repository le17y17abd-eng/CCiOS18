/* ControlCenter18 iOS 15 retry loader/attacher. */
typedef void *id;
typedef void *Class;
typedef void *SEL;
typedef void *IMP;
typedef void *Method;
typedef void *dispatch_queue_t;
typedef long long dispatch_time_t;

extern id objc_getClass(const char *name);
extern SEL sel_registerName(const char *name);
extern id objc_msgSend(id self, SEL op, ...);
extern Method class_getInstanceMethod(Class cls, SEL sel);
extern Method class_getClassMethod(Class cls, SEL sel);
extern IMP method_setImplementation(Method m, IMP imp);
extern void *dlopen(const char *path, int mode);
extern char *dlerror(void);
extern int open(const char *path, int flags, ...);
extern long write(int fd, const void *buf, unsigned long n);
extern int close(int fd);
extern unsigned long strlen(const char *s);
extern dispatch_queue_t dispatch_get_main_queue(void);
extern dispatch_time_t dispatch_time(dispatch_time_t when, long long delta);
extern void dispatch_after_f(dispatch_time_t when, dispatch_queue_t queue,
                             void *context, void (*work)(void *));

#define RTLD_NOW 2
#define RTLD_GLOBAL 8
#define O_WRONLY 0x0001
#define O_CREAT 0x0200
#define O_APPEND 0x0008
#define RETRY_NS 250000000LL
#define MAX_RETRIES 120

static IMP g_orig_viewDidLoad;
static int g_hook_installed;
static int g_main_loaded;
static int g_retries;

static void retry_install(void *unused);

static void force_log(const char *msg) {
    int fd = open("/var/mobile/cc18force.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    write(fd, msg, strlen(msg));
    write(fd, "\n", 1);
    close(fd);
}

static void force_attach(id overlay) {
    Class c = (Class)objc_getClass("C18Shell");
    if (!c) return;

    SEL shared = sel_registerName("shared");
    SEL root = sel_registerName("rootView");
    SEL attach = sel_registerName("attachToOverlay:");
    if (!class_getClassMethod(c, shared) ||
        !class_getInstanceMethod(c, root) ||
        !class_getInstanceMethod(c, attach)) return;

    id shell = ((id (*)(id, SEL))objc_msgSend)((id)c, shared);
    if (!shell) return;
    if (((id (*)(id, SEL))objc_msgSend)(shell, root)) return;

    ((void (*)(id, SEL, id))objc_msgSend)(shell, attach, overlay);
    force_log("C18Force: attachToOverlay called");
}

static void force_viewDidLoad(id self, SEL cmd) {
    if (g_orig_viewDidLoad)
        ((void (*)(id, SEL))g_orig_viewDidLoad)(self, cmd);
    force_attach(self);
}

static void schedule_retry(void) {
    dispatch_after_f(dispatch_time(0, RETRY_NS), dispatch_get_main_queue(),
                     0, retry_install);
}

static void retry_install(void *unused) {
    (void)unused;

    /* Retry the library load as well as class discovery. A transient loader
       failure must not permanently disable ControlCenter18 this session. */
    if (!g_main_loaded) {
        void *h = dlopen(
            "/var/jb/Library/MobileSubstrate/DynamicLibraries/ControlCenter18.dylib",
            RTLD_NOW | RTLD_GLOBAL);
        if (h) {
            g_main_loaded = 1;
            force_log("C18Force: ControlCenter18.dylib loaded");
        } else {
            char *e = dlerror();
            if (e) force_log(e);
            if (++g_retries < MAX_RETRIES) schedule_retry();
            else force_log("C18Force: failed to load ControlCenter18 after retries");
            return;
        }
    }

    Class overlay = (Class)objc_getClass("CCUIModularControlCenterOverlayViewController");
    if (!overlay) {
        if (++g_retries < MAX_RETRIES) schedule_retry();
        else force_log("C18Force: overlay class not found after 30 seconds");
        return;
    }

    Method m = class_getInstanceMethod(overlay, sel_registerName("viewDidLoad"));
    if (!m) {
        if (++g_retries < MAX_RETRIES) schedule_retry();
        else force_log("C18Force: overlay viewDidLoad unavailable after retries");
        return;
    }

    if (!g_hook_installed) {
        g_orig_viewDidLoad = method_setImplementation(m, (IMP)force_viewDidLoad);
        g_hook_installed = 1;
        force_log("C18Force: delayed viewDidLoad hook installed");
    }
}

__attribute__((constructor)) static void c18force_init(void) {
    force_log("C18Force: constructor");
    schedule_retry();
}
