#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <time.h>
#include <setjmp.h>
#include "aether_panic.h"
#include "aether_stringseq.h"
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <io.h>      // _setmode, _fileno
#include <fcntl.h>   // _O_BINARY
#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>
#else
#include <unistd.h>
#include <sched.h>
#endif
#ifdef _WIN32
#  define aether_aligned_alloc(align, size) _aligned_malloc((size), (align))
#else
#  define aether_aligned_alloc(align, size) aligned_alloc((align), (size))
#endif
#ifndef likely
#  if defined(__GNUC__) || defined(__clang__)
#    define likely(x)   __builtin_expect(!!(x), 1)
#    define unlikely(x) __builtin_expect(!!(x), 0)
#  else
#    define likely(x)   (x)
#    define unlikely(x) (x)
#  endif
#endif
#ifndef AETHER_GCC_COMPAT
#  if (defined(__GNUC__) || defined(__clang__)) && !defined(__EMSCRIPTEN__)
#    define AETHER_GCC_COMPAT 1
#  else
#    define AETHER_GCC_COMPAT 0
#  endif
#endif
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#ifdef _WIN32
static inline int64_t _aether_clock_ns(void) {
    LARGE_INTEGER freq, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (int64_t)((double)now.QuadPart / freq.QuadPart * 1000000000.0);
}
#elif defined(__EMSCRIPTEN__)
static inline int64_t _aether_clock_ns(void) {
    return (int64_t)(emscripten_get_now() * 1000000.0);
}
#elif defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 0)
static inline int64_t _aether_clock_ns(void) { return 0; }
#else
static inline int64_t _aether_clock_ns(void) {
    struct timespec _ts;
    clock_gettime(CLOCK_MONOTONIC, &_ts);
    return (int64_t)_ts.tv_sec * 1000000000LL + _ts.tv_nsec;
}
#endif
#include <stdarg.h>
static void* _aether_interp(const char* fmt, ...) {
    va_list args, args2;
    va_start(args, fmt);
    va_copy(args2, args);
    int len = vsnprintf(NULL, 0, fmt, args);
    va_end(args);
    char* str = (char*)malloc(len + 1);
    vsnprintf(str, len + 1, fmt, args2);
    va_end(args2);
    return (void*)str;
}
extern const char* aether_string_data(const void* s);
static inline const char* _aether_safe_str(const void* s) {
    if (!s) return "(null)";
    return aether_string_data(s);
}
extern void aether_sleep_ms(int ms);
#if !AETHER_GCC_COMPAT
static void* _aether_ref_new(intptr_t val) { intptr_t* r = malloc(sizeof(intptr_t)); *r = val; return (void*)r; }
#endif
typedef struct { void (*fn)(void); void* env; } _AeClosure;
static inline void* _aether_box_closure(_AeClosure c) { _AeClosure* p = malloc(sizeof(_AeClosure)); *p = c; return (void*)p; }
static inline _AeClosure _aether_unbox_closure(void* p) { return *(_AeClosure*)p; }
typedef struct { _AeClosure compute; intptr_t value; int evaluated; } _AeThunk;
static inline void* _aether_thunk_new(_AeClosure c) { _AeThunk* t = malloc(sizeof(_AeThunk)); t->compute = c; t->value = 0; t->evaluated = 0; return (void*)t; }
static inline intptr_t _aether_thunk_force(void* p) { _AeThunk* t = (_AeThunk*)p; if (!t->evaluated) { t->value = (intptr_t)((intptr_t(*)(void*))t->compute.fn)(t->compute.env); t->evaluated = 1; } return t->value; }
static inline void _aether_thunk_free(void* p) { if (p) free(p); }
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 1) && !defined(__arm__) && !defined(__thumb__)
#include <termios.h>
static struct termios _aether_orig_termios;
static void _aether_raw_mode(void) {
    tcgetattr(0, &_aether_orig_termios);
    struct termios raw = _aether_orig_termios;
    raw.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(0, TCSANOW, &raw);
}
static void _aether_cooked_mode(void) {
    tcsetattr(0, TCSANOW, &_aether_orig_termios);
}
#else
static void _aether_raw_mode(void) {}
static void _aether_cooked_mode(void) {}
#endif
static void* _aether_ctx_stack[64];
static int _aether_ctx_depth = 0;
static inline void _aether_ctx_push(void* ctx) { if (_aether_ctx_depth < 64) _aether_ctx_stack[_aether_ctx_depth++] = ctx; }
static inline void _aether_ctx_pop(void) { if (_aether_ctx_depth > 0) _aether_ctx_depth--; }
static inline void* _aether_ctx_get(void) { return _aether_ctx_depth > 0 ? _aether_ctx_stack[_aether_ctx_depth-1] : (void*)0; }

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

void aether_args_init(int argc, char** argv);

#include <stdatomic.h>

// Aether runtime libraries
#include "actor_state_machine.h"
#include "aether_send_message.h"
#include "aether_actor_thread.h"
#include "multicore_scheduler.h"
#include "aether_cpu_detect.h"
#include "aether_optimization_config.h"
#include "aether_supervision.h"
#include "aether_tracing.h"
#include "aether_bounds_check.h"
#include "aether_runtime_types.h"
#include "aether_compiler.h"

extern AETHER_TLS int current_core_id;

// Benchmark timing function
static inline uint64_t rdtsc() {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    return __rdtsc();
#elif defined(__x86_64__) || defined(__i386__)
    unsigned int lo, hi;
    __asm__ __volatile__ ("rdtsc" : "=a" (lo), "=d" (hi));
    return ((uint64_t)hi << 32) | lo;
#elif (defined(__aarch64__) || defined(__arm__)) && defined(__unix__)
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
#elif defined(__EMSCRIPTEN__)
    return (uint64_t)(emscripten_get_now() * 1000000.0);
#else
    return 0;
#endif
}
#if !AETHER_GCC_COMPAT
#include <stddef.h>
static intptr_t _aether_ask_helper(ActorBase* target, void* msg, size_t msg_size, int timeout_ms, size_t field_offset, size_t field_size) {
    void* reply = scheduler_ask_message(target, msg, msg_size, timeout_ms);
    if (!reply) return 0;
    intptr_t val = 0;
    memcpy(&val, (char*)reply + field_offset, field_size < sizeof(intptr_t) ? field_size : sizeof(intptr_t));
    free(reply);
    return val;
}
#endif


// Forward declarations
struct Calculator* spawn_Calculator(int preferred_core);
struct Counter* spawn_Counter(int preferred_core);

// Message: Add (2 fields)
typedef struct Add {
    int _message_id;
    int a;
    int b;
} Add;

// Type-specific memory pool for Add
// DECLARE_TYPE_POOL(Add)
// DECLARE_TLS_POOL(Add)

// Message: Subtract (2 fields)
typedef struct Subtract {
    int _message_id;
    int a;
    int b;
} Subtract;

// Type-specific memory pool for Subtract
// DECLARE_TYPE_POOL(Subtract)
// DECLARE_TLS_POOL(Subtract)

// Message: Multiply (2 fields)
typedef struct Multiply {
    int _message_id;
    int a;
    int b;
} Multiply;

// Type-specific memory pool for Multiply
// DECLARE_TYPE_POOL(Multiply)
// DECLARE_TLS_POOL(Multiply)

// Message: GetCount (0 fields)
typedef struct GetCount {
    int _message_id;
} GetCount;

// Type-specific memory pool for GetCount
// DECLARE_TYPE_POOL(GetCount)
// DECLARE_TLS_POOL(GetCount)

// Message: Result (1 fields)
typedef struct Result {
    int _message_id;
    intptr_t value;
} Result;

// Type-specific memory pool for Result
// DECLARE_TYPE_POOL(Result)
// DECLARE_TLS_POOL(Result)

// Message: CountResponse (1 fields)
typedef struct CountResponse {
    int _message_id;
    intptr_t count;
} CountResponse;

// Type-specific memory pool for CountResponse
// DECLARE_TYPE_POOL(CountResponse)
// DECLARE_TLS_POOL(CountResponse)

#ifdef _MSC_VER
__declspec(align(64))
#endif
typedef struct
#if defined(__GNUC__) || defined(__clang__)
__attribute__((aligned(64)))
#endif
Calculator {
    atomic_int active;       // Hot: checked every loop iteration
    int id;                  // Hot: used for identification
    Mailbox mailbox;         // Hot: message queue
    void (*step)(void*);     // Hot: message handler
    pthread_t thread;        // Warm: thread handle
    int auto_process;        // Warm: auto-processing flag
    atomic_int assigned_core; // Cold: core assignment (atomic for work-stealing)
    atomic_int migrate_to;    // Cold: affinity hint (-1 = none)
    atomic_int main_thread_only; // Cold: scheduler skip flag
    SPSCQueue* spsc_queue;   // Lock-free same-core messaging (lazy alloc)
    _Atomic(ActorReplySlot*) reply_slot; // Non-NULL only during ask/reply
    atomic_flag step_lock;   // Prevents concurrent step() during work-steal handoff
    uint64_t timeout_ns;     // Receive timeout (0 = none)
    uint64_t last_activity_ns; // Idle start timestamp (0 = not idle)
    atomic_int dead;         // Set when step() unwound via panic/signal

    atomic_int operations;
} Calculator;

static AETHER_HOT void Calculator_handle_Add(Calculator* self, void* _msg_data) {
    Add* _pattern = (Add*)_msg_data;
    int a = _pattern->a;
    int b = _pattern->b;
self->operations = (self->operations + 1);
printf("[Calculator] ");
fflush(stdout);
printf("%d", a);
fflush(stdout);
printf(" + ");
fflush(stdout);
printf("%d", b);
fflush(stdout);
printf(" = ");
fflush(stdout);
printf("%d", (a + b));
fflush(stdout);
printf("\n");
fflush(stdout);
    { Result _reply = { ._message_id = 4, .value = (a + b) }; scheduler_reply((ActorBase*)self, &_reply, sizeof(Result)); }
}

static AETHER_HOT void Calculator_handle_Subtract(Calculator* self, void* _msg_data) {
    Subtract* _pattern = (Subtract*)_msg_data;
    int a = _pattern->a;
    int b = _pattern->b;
self->operations = (self->operations + 1);
printf("[Calculator] ");
fflush(stdout);
printf("%d", a);
fflush(stdout);
printf(" - ");
fflush(stdout);
printf("%d", b);
fflush(stdout);
printf(" = ");
fflush(stdout);
printf("%d", (a - b));
fflush(stdout);
printf("\n");
fflush(stdout);
    { Result _reply = { ._message_id = 4, .value = (a - b) }; scheduler_reply((ActorBase*)self, &_reply, sizeof(Result)); }
}

static AETHER_HOT void Calculator_handle_Multiply(Calculator* self, void* _msg_data) {
    Multiply* _pattern = (Multiply*)_msg_data;
    int a = _pattern->a;
    int b = _pattern->b;
self->operations = (self->operations + 1);
printf("[Calculator] ");
fflush(stdout);
printf("%d", a);
fflush(stdout);
printf(" * ");
fflush(stdout);
printf("%d", b);
fflush(stdout);
printf(" = ");
fflush(stdout);
printf("%d", (a * b));
fflush(stdout);
printf("\n");
fflush(stdout);
    { Result _reply = { ._message_id = 4, .value = (a * b) }; scheduler_reply((ActorBase*)self, &_reply, sizeof(Result)); }
}

static AETHER_HOT void Calculator_handle_GetCount(Calculator* self, void* _msg_data) {
    GetCount* _pattern = (GetCount*)_msg_data;
    { CountResponse _reply = { ._message_id = 5, .count = self->operations }; scheduler_reply((ActorBase*)self, &_reply, sizeof(CountResponse)); }
}

typedef void (*Calculator_MessageHandler)(Calculator*, void*);
static Calculator_MessageHandler Calculator_handlers[256] = {0};
static int Calculator_handlers_initialized = 0;

static void Calculator_init_handlers(Calculator* self) {
    if (Calculator_handlers_initialized) return;
    Calculator_handlers[0] = Calculator_handle_Add;
    Calculator_handlers[1] = Calculator_handle_Subtract;
    Calculator_handlers[2] = Calculator_handle_Multiply;
    Calculator_handlers[3] = Calculator_handle_GetCount;
    Calculator_handlers_initialized = 1;
}

void Calculator_step(Calculator* self) {
    g_current_step_actor = self;
    Message msg;

    if (unlikely(!mailbox_receive(&self->mailbox, &msg))) {
        atomic_store_explicit(&self->active, 0, memory_order_relaxed);
        return;
    }
    g_current_reply_slot = msg._reply_slot;

    void* _msg_data = msg.payload_ptr;
    int _msg_id = msg.type;

    #if AETHER_GCC_COMPAT && !defined(__EMSCRIPTEN__)
    // COMPUTED GOTO DISPATCH - 15-30% faster than switch
    static void* dispatch_table[256] = {
        [0] = &&handle_Add,
        [1] = &&handle_Subtract,
        [2] = &&handle_Multiply,
        [3] = &&handle_GetCount,
    };
    if (likely(_msg_id >= 0 && _msg_id < 256 && dispatch_table[_msg_id])) {
        goto *dispatch_table[_msg_id];
    }
    #else
    // MSVC: switch-case dispatch fallback
    switch (_msg_id) {
    case 0: goto handle_Add;
    case 1: goto handle_Subtract;
    case 2: goto handle_Multiply;
    case 3: goto handle_GetCount;
    default: break;
    }
    #endif
    return;  // Unknown message type

    handle_Add:
        Calculator_handle_Add(self, _msg_data);
        aether_free_message(_msg_data);
        return;

    handle_Subtract:
        Calculator_handle_Subtract(self, _msg_data);
        aether_free_message(_msg_data);
        return;

    handle_Multiply:
        Calculator_handle_Multiply(self, _msg_data);
        aether_free_message(_msg_data);
        return;

    handle_GetCount:
        Calculator_handle_GetCount(self, _msg_data);
        aether_free_message(_msg_data);
        return;

}

Calculator* spawn_Calculator(int preferred_core) {
    // AETHER_SINGLE_CORE=1 forces all actors to core 0 (eliminates cross-core overhead)
    static int _single_core_cached = -1;
    if (_single_core_cached < 0) _single_core_cached = (getenv("AETHER_SINGLE_CORE") != NULL);
    int core = (preferred_core >= 0) ? preferred_core : (_single_core_cached ? 0 : -1);
    Calculator* actor = (Calculator*)scheduler_spawn_pooled(core, (void (*)(void*))Calculator_step, sizeof(Calculator));
    if (!actor) {
        // Fallback to aligned allocation if pool exhausted
        actor = aether_aligned_alloc(64, sizeof(Calculator));
        if (!actor) return NULL;
        actor->id = atomic_fetch_add(&next_actor_id, 1);
        atomic_init(&actor->assigned_core, -1);
        actor->step = (void (*)(void*))Calculator_step;
        mailbox_init(&actor->mailbox);
        atomic_flag_clear_explicit(&actor->step_lock, memory_order_relaxed);
        scheduler_register_actor((ActorBase*)actor, -1);
    }
    atomic_init(&actor->active, 0);  // inactive until first message send
    atomic_init(&actor->migrate_to, -1);
    atomic_init(&actor->dead, 0);
    actor->auto_process = 0;

    actor->operations = 0;

    #if AETHER_HAS_THREADS
    if (actor->auto_process) {
        pthread_create(&actor->thread, NULL, (void*(*)(void*))aether_actor_thread, actor);
    }
    #endif

    return actor;
}

void send_Calculator(Calculator* actor, int type, int payload) {
    Message msg = {type, 0, payload, NULL};
    if (atomic_load_explicit(&actor->assigned_core, memory_order_relaxed) == current_core_id) {
        scheduler_send_local((ActorBase*)actor, msg);
    } else {
        scheduler_send_remote((ActorBase*)actor, msg, current_core_id);
    }
}

// Message: Increment (1 fields)
typedef struct Increment {
    int _message_id;
    intptr_t amount;
} Increment;

// Type-specific memory pool for Increment
// DECLARE_TYPE_POOL(Increment)
// DECLARE_TLS_POOL(Increment)

// Message: GetValue (0 fields)
typedef struct GetValue {
    int _message_id;
} GetValue;

// Type-specific memory pool for GetValue
// DECLARE_TYPE_POOL(GetValue)
// DECLARE_TLS_POOL(GetValue)

// Message: ValueResponse (1 fields)
typedef struct ValueResponse {
    int _message_id;
    intptr_t val;
} ValueResponse;

// Type-specific memory pool for ValueResponse
// DECLARE_TYPE_POOL(ValueResponse)
// DECLARE_TLS_POOL(ValueResponse)

#ifdef _MSC_VER
__declspec(align(64))
#endif
typedef struct
#if defined(__GNUC__) || defined(__clang__)
__attribute__((aligned(64)))
#endif
Counter {
    atomic_int active;       // Hot: checked every loop iteration
    int id;                  // Hot: used for identification
    Mailbox mailbox;         // Hot: message queue
    void (*step)(void*);     // Hot: message handler
    pthread_t thread;        // Warm: thread handle
    int auto_process;        // Warm: auto-processing flag
    atomic_int assigned_core; // Cold: core assignment (atomic for work-stealing)
    atomic_int migrate_to;    // Cold: affinity hint (-1 = none)
    atomic_int main_thread_only; // Cold: scheduler skip flag
    SPSCQueue* spsc_queue;   // Lock-free same-core messaging (lazy alloc)
    _Atomic(ActorReplySlot*) reply_slot; // Non-NULL only during ask/reply
    atomic_flag step_lock;   // Prevents concurrent step() during work-steal handoff
    uint64_t timeout_ns;     // Receive timeout (0 = none)
    uint64_t last_activity_ns; // Idle start timestamp (0 = not idle)
    atomic_int dead;         // Set when step() unwound via panic/signal

    atomic_int value;
} Counter;

static AETHER_HOT void Counter_handle_Increment(Counter* self, void* _msg_data) {
    Increment* _pattern = (Increment*)_msg_data;
    intptr_t amount = _pattern->amount;
self->value = (self->value + amount);
printf("[Counter] Incremented by ");
fflush(stdout);
printf("%d", amount);
fflush(stdout);
printf(", now: ");
fflush(stdout);
printf("%d", self->value);
fflush(stdout);
printf("\n");
fflush(stdout);
}

static AETHER_HOT void Counter_handle_GetValue(Counter* self, void* _msg_data) {
    GetValue* _pattern = (GetValue*)_msg_data;
    { ValueResponse _reply = { ._message_id = 8, .val = self->value }; scheduler_reply((ActorBase*)self, &_reply, sizeof(ValueResponse)); }
}

typedef void (*Counter_MessageHandler)(Counter*, void*);
static Counter_MessageHandler Counter_handlers[256] = {0};
static int Counter_handlers_initialized = 0;

static void Counter_init_handlers(Counter* self) {
    if (Counter_handlers_initialized) return;
    Counter_handlers[6] = Counter_handle_Increment;
    Counter_handlers[7] = Counter_handle_GetValue;
    Counter_handlers_initialized = 1;
}

void Counter_step(Counter* self) {
    g_current_step_actor = self;
    Message msg;

    if (unlikely(!mailbox_receive(&self->mailbox, &msg))) {
        atomic_store_explicit(&self->active, 0, memory_order_relaxed);
        return;
    }
    g_current_reply_slot = msg._reply_slot;

    void* _msg_data = msg.payload_ptr;
    int _msg_id = msg.type;

    #if AETHER_GCC_COMPAT && !defined(__EMSCRIPTEN__)
    // COMPUTED GOTO DISPATCH - 15-30% faster than switch
    static void* dispatch_table[256] = {
        [6] = &&handle_Increment,
        [7] = &&handle_GetValue,
    };
    if (likely(_msg_id >= 0 && _msg_id < 256 && dispatch_table[_msg_id])) {
        goto *dispatch_table[_msg_id];
    }
    #else
    // MSVC: switch-case dispatch fallback
    switch (_msg_id) {
    case 6: goto handle_Increment;
    case 7: goto handle_GetValue;
    default: break;
    }
    #endif
    return;  // Unknown message type

    handle_Increment:
        if (_msg_data) {
            Counter_handle_Increment(self, _msg_data);
            aether_free_message(_msg_data);
        } else {
            Increment _msg_val = { ._message_id = msg.type, .amount = msg.payload_int };
            Counter_handle_Increment(self, &_msg_val);
        }
        return;

    handle_GetValue:
        Counter_handle_GetValue(self, _msg_data);
        aether_free_message(_msg_data);
        return;

}

Counter* spawn_Counter(int preferred_core) {
    // AETHER_SINGLE_CORE=1 forces all actors to core 0 (eliminates cross-core overhead)
    static int _single_core_cached = -1;
    if (_single_core_cached < 0) _single_core_cached = (getenv("AETHER_SINGLE_CORE") != NULL);
    int core = (preferred_core >= 0) ? preferred_core : (_single_core_cached ? 0 : -1);
    Counter* actor = (Counter*)scheduler_spawn_pooled(core, (void (*)(void*))Counter_step, sizeof(Counter));
    if (!actor) {
        // Fallback to aligned allocation if pool exhausted
        actor = aether_aligned_alloc(64, sizeof(Counter));
        if (!actor) return NULL;
        actor->id = atomic_fetch_add(&next_actor_id, 1);
        atomic_init(&actor->assigned_core, -1);
        actor->step = (void (*)(void*))Counter_step;
        mailbox_init(&actor->mailbox);
        atomic_flag_clear_explicit(&actor->step_lock, memory_order_relaxed);
        scheduler_register_actor((ActorBase*)actor, -1);
    }
    atomic_init(&actor->active, 0);  // inactive until first message send
    atomic_init(&actor->migrate_to, -1);
    atomic_init(&actor->dead, 0);
    actor->auto_process = 0;

    actor->value = 0;

    #if AETHER_HAS_THREADS
    if (actor->auto_process) {
        pthread_create(&actor->thread, NULL, (void*(*)(void*))aether_actor_thread, actor);
    }
    #endif

    return actor;
}

void send_Counter(Counter* actor, int type, int payload) {
    Message msg = {type, 0, payload, NULL};
    if (atomic_load_explicit(&actor->assigned_core, memory_order_relaxed) == current_core_id) {
        scheduler_send_local((ActorBase*)actor, msg);
    } else {
        scheduler_send_remote((ActorBase*)actor, msg, current_core_id);
    }
}

int main(int argc, char** argv) {
    #ifdef _WIN32
    SetConsoleOutputCP(65001);  // CP_UTF8
    SetConsoleCP(65001);
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
    #endif
    aether_args_init(argc, argv);
    int main_exit_ret = 0;

    // Initialize Aether runtime with auto-detected optimizations
    // TIER 1 (always-on): Actor pooling, Direct send, Adaptive batching
    // TIER 2 (auto-detect): SIMD (if AVX2/NEON), MWAIT (if supported)
    int num_cores = cpu_recommend_cores();
    scheduler_init(num_cores);  // Auto-detects hardware capabilities

    #ifdef AETHER_VERBOSE
    aether_print_config();
    #endif

    scheduler_start();
    current_core_id = -1;  // Main thread is not a scheduler thread

    {
printf("=== Ask Pattern Examples ===\n\n");
fflush(stdout);
Calculator* calc = spawn_Calculator(-1);
printf("1. Calculator with reply:\n");
fflush(stdout);
{ Add _msg = { ._message_id = 0, .a = 10, .b = 5 }; aether_send_message((void*)(calc), &_msg, sizeof(Add)); };
{ Subtract _msg = { ._message_id = 1, .a = 20, .b = 8 }; aether_send_message((void*)(calc), &_msg, sizeof(Subtract)); };
{ Multiply _msg = { ._message_id = 2, .a = 7, .b = 6 }; aether_send_message((void*)(calc), &_msg, sizeof(Multiply)); };
scheduler_wait();
printf("\n");
fflush(stdout);
printf("2. Query actor state:\n");
fflush(stdout);
printf("   Operations performed: ");
fflush(stdout);
printf("%d", atomic_load(&calc->operations));
fflush(stdout);
printf("\n\n");
fflush(stdout);
printf("3. Counter with reply:\n");
fflush(stdout);
Counter* counter = spawn_Counter(-1);
{ Message _imsg = {6, 0, 10, NULL, {NULL, 0, 0}}; scheduler_send_remote((ActorBase*)(counter), _imsg, current_core_id); };
{ Message _imsg = {6, 0, 5, NULL, {NULL, 0, 0}}; scheduler_send_remote((ActorBase*)(counter), _imsg, current_core_id); };
{ Message _imsg = {6, 0, 3, NULL, {NULL, 0, 0}}; scheduler_send_remote((ActorBase*)(counter), _imsg, current_core_id); };
scheduler_wait();
printf("   Final value: ");
fflush(stdout);
printf("%d", atomic_load(&counter->value));
fflush(stdout);
printf("\n\n");
fflush(stdout);
printf("4. Synchronous ask with ? operator:\n");
fflush(stdout);
Calculator* calc2 = spawn_Calculator(-1);
int result =
#if AETHER_GCC_COMPAT
({ Add _msg = { ._message_id = 0, .a = 100, .b = 200 }; void* _ask_r = scheduler_ask_message((ActorBase*)(calc2), &_msg, sizeof(Add), 5000); int _ask_val = _ask_r ? ((Result*)_ask_r)->value : 0; free(_ask_r); _ask_val; })
#else
_aether_ask_helper((ActorBase*)(calc2), &(Add){ ._message_id = 0, .a = 100, .b = 200 }, sizeof(Add), 5000, offsetof(Result, value), sizeof(int))
#endif
;
printf("   Asked 100 + 200, got reply\n");
fflush(stdout);
int result2 =
#if AETHER_GCC_COMPAT
({ Multiply _msg = { ._message_id = 2, .a = 7, .b = 8 }; void* _ask_r = scheduler_ask_message((ActorBase*)(calc2), &_msg, sizeof(Multiply), 5000); int _ask_val = _ask_r ? ((Result*)_ask_r)->value : 0; free(_ask_r); _ask_val; })
#else
_aether_ask_helper((ActorBase*)(calc2), &(Multiply){ ._message_id = 2, .a = 7, .b = 8 }, sizeof(Multiply), 5000, offsetof(Result, value), sizeof(int))
#endif
;
printf("   Asked 7 * 8, got reply\n");
fflush(stdout);
printf("\n=== Ask Pattern Complete ===\n");
fflush(stdout);
    }
    main_exit:

    // Wait for quiescence, stop scheduler threads, and join them
    scheduler_shutdown();

    // Message pool statistics
    {
        uint64_t pool_hits = 0, pool_misses = 0, too_large = 0;
        aether_message_pool_stats(&pool_hits, &pool_misses, &too_large);
        if (pool_hits + pool_misses + too_large > 0) {
            printf("\n=== Message Pool Statistics ===\n");
            printf("Pool hits:      %llu\n", (unsigned long long)pool_hits);
            printf("Pool misses:    %llu (exhausted)\n", (unsigned long long)pool_misses);
            printf("Too large:      %llu (>256 bytes)\n", (unsigned long long)too_large);
            uint64_t total = pool_hits + pool_misses + too_large;
            double hit_rate = (double)pool_hits / total * 100.0;
            printf("Hit rate:       %.1f%%\n", hit_rate);
        }
    }

    return main_exit_ret;
}
