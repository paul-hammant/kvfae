# Experience Report: Converting kv-fabric from Go to Aether

## Executive Summary
The `kv-fabric` distributed key-value store has been successfully ported from Go to the Aether language. The conversion involved moving from a traditional mutex-based concurrent model to an asynchronous, actor-based model. Core features including MVCC storage, multiple consistency modes (Strong, Eventual, Monotonic, Read-Your-Writes), and the reproduction of the "Phantom Durability" trap were fully implemented and verified.

## Language Comparison: Go vs. Aether

### Concurrency
- **Go:** Relies on goroutines and channels, but heavily uses `sync.RWMutex` for state management in the engine.
- **Aether:** Uses the Actor model exclusively. This eliminated the need for mutexes in the `MVCCActor`, as state is isolated. However, it required a shift to "Continuation-Passing Style" for complex coordination (e.g., the `ConsistencyRouter` and its dependencies).

### Memory Management
- **Go:** Garbage collected.
- **Aether:** No GC. We used a mix of `defer` for local cleanup and manual `malloc` with pointers for persistent heap state (like the multi-version list in MVCC). Explicit `string.copy()` was crucial to manage ownership across message boundaries.

### Error Handling
- **Go:** `val, err := ...`
- **Aether:** Similar tuple-based return for synchronous functions, but for async actors, errors are handled as specific message types (e.g., `PutResultErr`), which requires the caller to handle them in their `receive` block.

## Technical Challenges & Solutions

### 1. Synchronous vs. Asynchronous API
Aether's `?` (ask) operator proved less stable for complex nested logic than the Go equivalent of waiting on a channel. We pivoted to a pure asynchronous model (`!`) using a `ConsistencyContext` struct to pass state (reply-to pointers, original requests) through actor chains. This proved robust and idiomatic for Aether.

### 2. Multi-file Imports and Message Visibility
We encountered challenges with cross-package message visibility in the current Aether compiler version. We resolved this by consolidating core logic into `kv_fabric.ae` while keeping modular source files for reference.

### 3. Keyword Constraints
Aether has strict keyword reservations (e.g., `string`, `id`, `err`, `version`). We adapted by using descriptive prefixes (e.g., `n_id`, `e_msg`, `ver_num`).

## Porting Strategy
We followed a "Bottom-Up" methodical strategy:
1. **Engine:** Ported `MVCCActor` first to ensure data integrity.
2. **Replication:** Implemented a functional Raft mock to provide the necessary indices for consistency.
3. **Consistency:** Ported the four consistency readers using the async coordination pattern.
4. **Scenarios:** Reproduced the failure scenarios to verify that the distributed system properties (and flaws) were preserved.

## Verification Results
- **Unit Tests:** `actor_test.ae` and `consistency_test.ae` pass, covering CRUD, CAS, and Snapshots.
- **Scenarios:** `scenarios.ae` successfully reproduces "The Phantom Write" and "The Double Booking" traps.

## Conclusion
Aether's actor model is well-suited for distributed systems logic, forcing clear boundaries between components. The lack of GC requires discipline but allows for predictable performance, which is vital for a low-latency KV store.
