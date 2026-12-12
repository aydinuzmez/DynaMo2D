# Threading model

A desktop session starts and stops its core on the Qt GUI thread. A headless session uses its main thread. The core lifecycle object and its synchronous log sink belong to the creating thread. A sink that forwards events elsewhere must copy the record's string data before dispatching.

Qt owns native surface creation, window events and destruction. Dawn callback delivery for adapter discovery, device creation, pipeline creation, and device loss is driven by the viewport through event processing. Initialization uses callbacks and bounded retries on the GUI event loop. Retries do not depend on a window-system update event. The viewport redraws on expose, size and display-scale changes. Dawn and the driver manage their own worker threads.

The session owner serializes validated commands. Committed listeners run on the owner thread, and immutable runtime snapshots can be passed to workers. Other threads can produce proposals or consume immutable, revision-tagged snapshots. Background results must be checked against the current revision before applying. Worker scheduling and results must preserve deterministic evaluation and command ordering.
