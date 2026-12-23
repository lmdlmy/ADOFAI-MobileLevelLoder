#pragma once
#include <jni.h>

namespace storage {
enum class State { Legacy, Granted, MissingDeclaration, Denied, Unavailable };
void init(JavaVM* vm);
State check();
bool request();
}
