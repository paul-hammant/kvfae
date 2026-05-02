# Experience Report: Converting kv-fabric from Go to Aether

## Executive Summary
The `kv-fabric` distributed key-value store has been successfully ported from Go to the Aether language. The conversion involved moving from a traditional mutex-based concurrent model to an asynchronous, actor-based model. Core features including MVCC storage, multiple consistency modes (Strong, Eventual, Monotonic, Read-Your-Writes), and failure scenarios were fully implemented and verified using integrated actor tests.

## Language Comparison: Go vs. Aether

### Concurrency
- **Go:** Relies on goroutines and channels, heavily using `sync.RWMutex` for state management in the engine.
- **Aether:** Uses the Actor model exclusively. This eliminated the need for mutexes in the `MVCCActor`, as state is isolated. Coordination between components (e.g., consistency readers) is handled via asynchronous message passing.

### Memory Management
- **Go:** Garbage collected.
- **Aether:** Manual memory management. The port uses explicit `malloc` and `free` for versioned data and result structures. Managing string ownership across message boundaries via `string.copy()` and manual freeing was a key learning point.

### Error Handling
- **Go:** Multi-value returns (`val, err := ...`).
- **Aether:** Uses a similar tuple-based return for synchronous functions, while asynchronous actor errors are communicated via specific result messages (e.g., `PutResultErr`).

## Technical Challenges & Solutions

### 1. Asynchronous Coordination
Implementing consistency levels like Read-Your-Writes required chaining multiple asynchronous messages (Raft status check -> Store read -> Client reply). This was solved using a `ConsistencyContext` struct to pass state through the chain.

### 2. Low-Level Control
Aether provides direct access to memory, which is advantageous for optimizing the storage engine. However, the lack of GC requires rigorous tracking of every allocation, especially in the multi-versioned chain where old versions are collected by a background GC process.

### 3. Integrated Verification
To prove the port's fidelity, the `scenarios.ae` script was updated to use the real ported actors rather than mocks. This verified that the `MVCCActor` and `ConsistencyRouter` logic correctly reproduce distributed system phenomena like "The Phantom Write."

## Conclusion
Aether's actor model is a powerful fit for distributed systems logic, enforcing isolation and clear communication protocols. The transition from Go required a shift in mindset regarding memory and asynchronous flow, resulting in a more explicit and potentially more performant implementation.
