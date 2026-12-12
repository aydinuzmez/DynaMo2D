# Event system

Listeners receive one synchronous `ProjectChange` after each effective transaction, undo or redo. Its revision pair and edit kind identify completion. Entries classify creates, modifications and deletes, with a hierarchy-change flag for affected object records. Changes are net differences and ordered by persistent ID. Object changes precede asset changes in the payload's logical ordering. Listeners run in registration order.

Keep a subscription token alive on the document owner thread. Releasing its last copy disconnects it. A listener may inspect the committed document and disconnect a subscription. The owning host must keep the document alive until dispatch returns. Mutations, save, and new subscriptions during dispatch are rejected. Exceptions from listeners are isolated and do not unwind a committed edit. Copy the event to send it to workers. The event reference is valid only for the callback.
