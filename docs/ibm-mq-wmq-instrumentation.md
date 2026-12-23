# IBM MQ (IBM MQ classes for .NET) instrumentation

## Scope

This instrumentation targets applications that talk to IBM MQ through the
IBM MQ classes for .NET (`IBM.WMQ`), the
[IBMMQDotnetClient](https://www.nuget.org/packages/IBMMQDotnetClient) package,
assembly `amqmdnetstd`. Supported versions are `9.0.0` and later, up to and
including `10.x`.

The XMS.NET client sends and receives through these classes. Calls made by
XMS.NET are not instrumented here, so an XMS.NET application gets the spans
described in [IBM MQ (XMS.NET) instrumentation](ibm-mq-xms-instrumentation.md)
and no others. The caller is detected the first time a queue, topic or queue
manager object is used, by the assembly of the code calling it.

## Instrumented methods

Each method below is the one the other overloads call, so every `Put` and `Get`
overload of `MQQueue`, `MQTopic` and `MQQueueManager` is covered once.

| Assembly      | Type                     | Method | Signature                                                                             | Span kind |
| ------------- | ------------------------ | ------ | ------------------------------------------------------------------------------------- | --------- |
| `amqmdnetstd` | `IBM.WMQ.MQDestination`  | `Put`  | `Put(MQMessage, MQPutMessageOptions)`                                                 | Producer  |
| `amqmdnetstd` | `IBM.WMQ.MQQueueManager` | `Put`  | `Put(Int32, String, String, String, MQMessage, MQPutMessageOptions, String)` (MQPUT1) | Producer  |
| `amqmdnetstd` | `IBM.WMQ.MQDestination`  | `Get`  | `Get(MQMessage, MQGetMessageOptions, Int32)`                                          | Consumer  |

## Span names

Span names use the `{operation} {destination}` pattern from the messaging
semantic conventions:

* `send {destination}` for `Put`.
* `receive {destination}` for `Get`.

When the destination name is not known, the span is named after the operation
alone: `send` or `receive`. This is the case for `MQTopic`, which does not keep
the topic string.

## Attributes

| Attribute                           | Source                                                                                                    |
| ----------------------------------- | --------------------------------------------------------------------------------------------------------- |
| `messaging.system.name`             | Always `ibm.mq`.                                                                                          |
| `messaging.operation.name`          | `send` or `receive`.                                                                                      |
| `messaging.operation.type`          | `send` or `receive`.                                                                                      |
| `messaging.destination.name`        | The queue name, or for an MQPUT1 the queue name or topic string.                                          |
| `messaging.message.id`              | The message id, as `ID:` and the 24 bytes in lower case hex, as JMS and XMS.NET report it.                |
| `messaging.message.conversation_id` | The correlation id, in the same form, when it is set.                                                     |
| `ibm.mq.browse`                     | `true` when the `Get` browses (`MQGMO_BROWSE_FIRST`, `_NEXT` or `_MSG_UNDER_CURSOR`) and does not remove. |
| `error.type`                        | The reason code name of the `MQException`, for example `MQRC_Q_FULL`, or the exception type for others.   |

A `Get` that finds no message (`MQRC_NO_MSG_AVAILABLE`) is the normal result of
polling, not an error, and produces no span.

### Experimental attributes

| Attribute                 | Source                                                                                                        |
| ------------------------- | ------------------------------------------------------------------------------------------------------------- |
| `ibm.mq.queue_manager.id` | The identifier of the queue manager the operation went through, from `MQQueueManager.QueueManagerIdentifier`. |

`ibm.mq.queue_manager.id` is set only when
`OTEL_DOTNET_AUTO_WMQ_EXPERIMENTAL_SPAN_ATTRIBUTES` is `true` (default
`false` — see [`docs/config.md`](config.md#instrumentation-options)), or
`experimental_span_attributes` is `true` under `wmq` in the file-based
configuration. Unlike the XMS.NET client, which caches the value, the MQ classes
read it with an MQINQ call, so each span costs one round trip to the queue
manager. The value is read for every span and never cached, because an automatic
client reconnect can land on a different queue manager. Reading it also sets the
completion and reason codes the queue manager object reports for its last call.

## Context propagation

W3C trace context (`traceparent` and `tracestate`) is added to outgoing messages
as string message properties on `Put` and read from incoming messages on `Get`.
The client writes the properties in an MQRFH2 header, the same way XMS.NET and
JMS do, so a message sent through one of these clients is continued by the others.
The consumer span is a trace root with a link to the producer span.

Keep in mind when enabling this on a queue read by applications that do not use
the message properties API: with the default `PROPCTL(COMPAT)` on the queue, a
message that has properties is delivered to such an application with an MQRFH2
header in front of the body. The MQ classes for .NET and JMS strip the header,
the C and COBOL clients do not.

## Enablement

All instrumentations, including this one, are enabled by default for all signal
types (traces, metrics, and logs) — see
[`docs/config.md`](config.md#instrumentations).

To explicitly disable only this instrumentation for traces, set:

```bash
export OTEL_DOTNET_AUTO_TRACES_WMQ_INSTRUMENTATION_ENABLED=false
```

## Known limitations

* The consumer span covers the `Get` call, including the time spent waiting for
  a message, but it is created after the call returns, so it is not the active
  span while the call blocks.
* A `Get` that returns no message produces no span.
* `MQTopic` destinations have no destination name, see above.
* Transacted units of work (`Begin`, `Commit`, `Backout`) are not modeled.
* .NET Framework is untested. The assembly is named `amqmdnet` there, which is
  not instrumented.
* The integration test requires the IBM MQ container image
  (`icr.io/ibm-messaging/mq`), which is not available for arm64, so the tests
  skip on arm64 runners.
