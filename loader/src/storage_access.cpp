#include "storage_access.hpp"
#include "util.hpp"
#include <cstring>

namespace storage {
namespace {
JavaVM* vm;
jclass player;
jfieldID current;
int sdk;

// Called on Unity's GL thread. Do not detach threads owned by Unity or ART.
struct Frame {
    JNIEnv* e = nullptr;
    bool attached = false;
    bool pushed = false;
    Frame() {
        if (!vm) return;
        jint rc = vm->GetEnv(reinterpret_cast<void**>(&e), JNI_VERSION_1_6);
        if (rc == JNI_EDETACHED) {
            if (vm->AttachCurrentThread(&e,nullptr) != JNI_OK) return;
            attached = true;
        } else if (rc != JNI_OK) return;
        pushed = e->PushLocalFrame(40) == JNI_OK;
        if (!pushed) e->ExceptionClear();
    }
    ~Frame() {
        if (pushed) {
            if (e->ExceptionCheck()) e->ExceptionClear();
            e->PopLocalFrame(nullptr);
        }
        if (attached) vm->DetachCurrentThread();
    }
    jobject activity() {
        if (!pushed || !player || !current) return nullptr;
        auto a = e->GetStaticObjectField(player,current);
        return e->ExceptionCheck() ? nullptr : a;
    }
};

template<class... Args>
jobject call(JNIEnv* e, jobject object, const char* name, const char* sig, Args... args) {
    if (!object || e->ExceptionCheck()) return nullptr;
    auto cls = e->GetObjectClass(object);
    if (!cls) return nullptr;
    auto id = e->GetMethodID(cls,name,sig);
    if (!id) return nullptr;
    auto result = e->CallObjectMethod(object,id,args...);
    return e->ExceptionCheck() ? nullptr : result;
}

State declaration(JNIEnv* e, jobject activity) {
    auto pkg = call(e,activity,"getPackageName","()Ljava/lang/String;");
    auto pm = call(e,activity,"getPackageManager","()Landroid/content/pm/PackageManager;");
    auto info = call(e,pm,"getPackageInfo","(Ljava/lang/String;I)Landroid/content/pm/PackageInfo;",pkg,0x1000);
    if (!info) return State::Unavailable;
    auto cls = e->GetObjectClass(info);
    if (!cls) return State::Unavailable;
    auto id = e->GetFieldID(cls,"requestedPermissions","[Ljava/lang/String;");
    if (!id) return State::Unavailable;
    auto list = static_cast<jobjectArray>(e->GetObjectField(info,id));
    if (e->ExceptionCheck()) return State::Unavailable;
    const jsize n = list ? e->GetArrayLength(list) : 0;
    for (jsize i=0; i<n; ++i) {
        auto item = static_cast<jstring>(e->GetObjectArrayElement(list,i));
        if (!item) return State::Unavailable;
        auto str = e->GetStringUTFChars(item,nullptr);
        if (!str) return State::Unavailable;
        bool found = !strcmp(str,"android.permission.MANAGE_EXTERNAL_STORAGE");
        e->ReleaseStringUTFChars(item,str);
        e->DeleteLocalRef(item);
        if (found) return State::Denied;
    }
    return State::MissingDeclaration;
}

bool launch(JNIEnv* e, jobject activity, bool specific) {
    auto cls = e->FindClass("android/content/Intent");
    if (!cls) return false;
    auto ctor = e->GetMethodID(cls,"<init>","(Ljava/lang/String;)V");
    if (!ctor) return false;
    auto action = e->NewStringUTF(specific ? "android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION"
                                           : "android.settings.MANAGE_ALL_FILES_ACCESS_PERMISSION");
    if (!action) return false;
    auto intent = e->NewObject(cls,ctor,action);
    if (!intent || e->ExceptionCheck()) return false;
    if (specific) {
        auto name = call(e,activity,"getPackageName","()Ljava/lang/String;");
        if (!name) return false;
        auto uri = e->FindClass("android/net/Uri");
        if (!uri) return false;
        auto from = e->GetStaticMethodID(uri,"fromParts","(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;");
        if (!from) return false;
        auto scheme = e->NewStringUTF("package");
        if (!scheme) return false;
        auto data = e->CallStaticObjectMethod(uri,from,scheme,name,nullptr);
        if (e->ExceptionCheck() || !data ||
            !call(e,intent,"setData","(Landroid/net/Uri;)Landroid/content/Intent;",data)) return false;
    }
    auto host = e->GetObjectClass(activity);
    if (!host) return false;
    auto start = e->GetMethodID(host,"startActivity","(Landroid/content/Intent;)V");
    if (!start) return false;
    e->CallVoidMethod(activity,start,intent);
    return !e->ExceptionCheck();
}
}

void init(JavaVM* java) {
    vm = java;
    Frame f;
    if (!f.pushed) return;
    auto e = f.e;
    auto version = e->FindClass("android/os/Build$VERSION");
    if (!version) return;
    auto field = e->GetStaticFieldID(version,"SDK_INT","I");
    if (!field) return;
    sdk = e->GetStaticIntField(version,field);
    if (e->ExceptionCheck() || sdk < 30) return;
    // JNI_OnLoad has the application's class loader. Keep only the class,
    // never a stale Activity after rotation or recreation.
    auto unity = e->FindClass("com/unity3d/player/UnityPlayer");
    if (!unity) return;
    player = static_cast<jclass>(e->NewGlobalRef(unity));
    if (player) current = e->GetStaticFieldID(player,"currentActivity","Landroid/app/Activity;");
}

State check() {
    if (sdk > 0 && sdk < 30) return State::Legacy;
    Frame f;
    if (!f.pushed || !sdk) return State::Unavailable;
    auto e = f.e;
    auto env = e->FindClass("android/os/Environment");
    if (!env) return State::Unavailable;
    auto test = e->GetStaticMethodID(env,"isExternalStorageManager","()Z");
    if (!test) return State::Unavailable;
    auto granted = e->CallStaticBooleanMethod(env,test);
    if (e->ExceptionCheck()) return State::Unavailable;
    if (granted) return State::Granted;
    auto a = f.activity();
    return a ? declaration(e,a) : State::Unavailable;
}

bool request() {
    if (sdk < 30) return false;
    Frame f;
    auto a = f.activity();
    if (!a) return false;
    if (launch(f.e,a,true)) return true;
    f.e->ExceptionClear();
    LOGW("storage: app settings unavailable, trying system list");
    return launch(f.e,a,false);
}
}
