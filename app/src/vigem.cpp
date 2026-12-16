#include "vigem.h"

bool ViGEmBus::Connect() {
    if (!csInit_) {
        InitializeCriticalSection(&cs_);
        csInit_ = true;
    }
    Lock();
    if (client_) {
        Unlock();
        return true;
    }
    PVIGEM_CLIENT c = vigem_alloc();
    if (!c) {
        Unlock();
        return false;
    }
    VIGEM_ERROR e = vigem_connect(c);
    if (!VIGEM_SUCCESS(e)) {
        Log(L"ViGEmBus: vigem_connect failed: 0x%08X", (unsigned)e);
        vigem_free(c);
        Unlock();
        return false;
    }
    client_ = c;
    Unlock();
    return true;
}

void ViGEmBus::Shutdown() {
    if (!csInit_) return;
    Lock();
    if (client_) {
        vigem_disconnect(client_);
        vigem_free(client_);
        client_ = nullptr;
    }
    Unlock();
}

PVIGEM_TARGET ViGEmBus::AddX360(PFN_VIGEM_X360_NOTIFICATION cb, void* userData, VIGEM_ERROR* errOut) {
    PVIGEM_TARGET result = nullptr;
    VIGEM_ERROR err = VIGEM_ERROR_BUS_INVALID_HANDLE;
    Lock();
    if (client_) {
        PVIGEM_TARGET t = vigem_target_x360_alloc();
        if (t) {
            err = vigem_target_add(client_, t);
            if (VIGEM_SUCCESS(err)) {
                if (cb) {
                    VIGEM_ERROR ne = vigem_target_x360_register_notification(client_, t, cb, userData);
                    if (!VIGEM_SUCCESS(ne)) Log(L"ViGEm: register_notification failed: 0x%08X", (unsigned)ne);
                }
                result = t;
            } else {
                Log(L"ViGEm: target_add failed: 0x%08X", (unsigned)err);
                vigem_target_free(t);
            }
        }
    }
    Unlock();
    if (errOut) *errOut = err;
    return result;
}

bool ViGEmBus::Update(PVIGEM_TARGET t, const XUSB_REPORT& report) {
    if (!t) return false;
    Lock();
    bool ok = false;
    if (client_) ok = VIGEM_SUCCESS(vigem_target_x360_update(client_, t, report));
    Unlock();
    return ok;
}

void ViGEmBus::RemoveX360(PVIGEM_TARGET t) {
    if (!t) return;
    Lock();
    if (client_) {
        vigem_target_x360_unregister_notification(t);
        vigem_target_remove(client_, t);
    }
    vigem_target_free(t);
    Unlock();
}

int ViGEmBus::UserIndex(PVIGEM_TARGET t) {
    if (!t) return -1;
    ULONG idx = 0xFFFFFFFF;
    Lock();
    VIGEM_ERROR e = client_ ? vigem_target_x360_get_user_index(client_, t, &idx) : VIGEM_ERROR_BUS_INVALID_HANDLE;
    Unlock();
    if (!VIGEM_SUCCESS(e) || idx > 3) return -1;
    return (int)idx;
}
