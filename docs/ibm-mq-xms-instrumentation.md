# IBM MQ (XMS.NET) instrumentation

## Scope

This instrumentation targets applications that talk to IBM MQ through the IBM
XMS.NET client, the [IBMXMSDotnetClient](https://www.nuget.org/packages/IBMXMSDotnetClient)
package, assembly `amqmxmsstd`. Supported versions are `9.0.0` and later,
up to and including `10.x`.

XMS.NET sends and receives through the IBM MQ classes for .NET. Those calls are
not traced separately, see
[IBM MQ (IBM MQ classes for .NET) instrumentation](ibm-mq-wmq-instrumentation.md).

## Instrumented methods

| Assembly     | Type                                                | Method          | Signature                                                  | Span kind                 |
| ------------ | --------------------------------------------------- | --------------- | ---------------------------------------------------------- | ------------------------- |
| `amqmxmsstd` | `IBM.XMS.Client.Impl.XmsMessageProducerImpl`        | `Send`          | `Send(IMessage)`                                           | Producer                  |
| `amqmxmsstd` | `IBM.XMS.Client.Impl.XmsMessageProducerImpl`        | `Send`          | `Send(IMessage, DeliveryMode, Int32, Int64)`               | Producer                  |
| `amqmxmsstd` | `IBM.XMS.Client.Impl.XmsMessageProducerImpl`        | `Send`          | `Send(IDestination, IMessage)`                             | Producer                  |
| `amqmxmsstd` | `IBM.XMS.Client.Impl.XmsMessageProducerImpl`        | `Send`          | `Send(IDestination, IMessage, DeliveryMode, Int32, Int64)` | Producer                  |
| `amqmxmsstd` | `IBM.XMS.Client.Impl.XmsMessageConsumerImpl`        | `Receive`       | `Receive()`                                                | Consumer                  |
| `amqmxmsstd` | `IBM.XMS.Client.Impl.XmsMessageConsumerImpl`        | `Receive`       | `Receive(Int64)`                                           | Consumer                  |
| `amqmxmsstd` | `IBM.XMS.Client.Impl.XmsMessageConsumerImpl`        | `ReceiveNoWait` | `ReceiveNoWait()`                                          | Consumer                  |
| `amqmxmsstd` | `IBM.XMS.Client.Impl.XmsProviderMessageListener`    | `OnMessage`     | `OnMessage(ProviderMessage)`                               | Consumer (async delivery) |

## Span names

Span names use the `{operation} {destination}` pattern from the messaging
semantic conventions:

* `send {destination}` for `Send` overloads.
* `receive {destination}` for `Receive` / `Receive(Int64)` / `ReceiveNoWait`.
* `process {destination}` for `XmsProviderMessageListener.OnMessage`.

When the destination name cannot be resolved (for example the destination
object could not be inspected at the time the span is created), the span name
falls back to the bare operation name: `send`, `receive`, or `process`.

## Attributes

| Attribute                           | Source                                                               |
| ----------------------------------- | -------------------------------------------------------------------- |
| `messaging.system.name`             | Always `ibm.mq`.                                                     |
| `messaging.operation.name`          | `send`, `receive`, or `process`, matching the operation table above. |
| `messaging.operation.type`          | `send`, `receive`, or `process`, matching the operation table above. |
| `messaging.destination.name`        | The resolved queue or topic name for the message.                    |
| `messaging.message.id`              | The message's `JMSMessageID`.                                        |
| `messaging.message.conversation_id` | The message's `JMSCorrelationID`.                                    |
| `error.type`                        | The exception type name, set only when the operation throws.         |

### Experimental attributes

| Attribute                 | Source                                                                                                                                                                                                  |
| ------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `ibm.mq.queue_manager.id` | The IBM MQ queue manager identifier resolved on the connection, read client-side with no MQI round trip. Present on producer (`send`), sync consumer (`receive`), and async consumer (`process`) spans. |

`ibm.mq.queue_manager.id` is set only when
`OTEL_DOTNET_AUTO_XMS_EXPERIMENTAL_SPAN_ATTRIBUTES` is `true` (default
`false` — see [`docs/config.md`](config.md#instrumentation-options)), or
`experimental_span_attributes` is `true` under `xms` in the file-based
configuration. The value is read fresh on every span, never cached: IBM
refreshes the resolved connection properties after an automatic client
reconnect, which can land on a different queue manager.

## Context propagation

W3C trace context (`traceparent` and `tracestate`) is injected into outgoing
XMS messages on `Send` and extracted from incoming XMS messages on `Receive` /
`ReceiveNoWait` / `OnMessage`, carried as string message properties.

**Caveat — header name sanitization:** JMS/XMS message property names must be
valid Java identifiers. Any character in a propagator header name that falls
outside `[A-Za-z0-9_]` is replaced with `_` both when the header is injected
(written as a message property) and when it is extracted (read back as a
message property). `traceparent` and `tracestate` are themselves unaffected,
since both names are already composed only of characters in `[A-Za-z0-9_]`.
Propagators that use header names containing characters outside that set will
have those characters replaced with `_` on the wire; a non-OTel-instrumented
consumer that reads the raw XMS message properties directly will see the
sanitized property name rather than the original header name.

## Enablement

All instrumentations, including this one, are enabled by default for all
signal types (traces, metrics, and logs) — see
[`docs/config.md`](config.md#instrumentations). No action is required to turn
this instrumentation on if instrumentations are otherwise left at their
defaults.

To explicitly disable only this instrumentation for traces, set:

```bash
export OTEL_DOTNET_AUTO_TRACES_XMS_INSTRUMENTATION_ENABLED=false
```

This follows the general pattern documented in `docs/config.md`:
`OTEL_DOTNET_AUTO_TRACES_{0}_INSTRUMENTATION_ENABLED`, where `{0}` is the
uppercase instrumentation id (`XMS`), and overrides
`OTEL_DOTNET_AUTO_TRACES_INSTRUMENTATION_ENABLED`, which in turn overrides the
global `OTEL_DOTNET_AUTO_INSTRUMENTATION_ENABLED`. There is no variant of
these variables that takes a list of instrumentation ids to select — each
variable is a single boolean applied either to all instrumentations for a
signal (`OTEL_DOTNET_AUTO_TRACES_INSTRUMENTATION_ENABLED`) or to one specific
instrumentation for a signal
(`OTEL_DOTNET_AUTO_TRACES_XMS_INSTRUMENTATION_ENABLED`).

## Known limitations

* Synchronous `Receive` / `Receive(Int64)` / `ReceiveNoWait` spans are created
  after the call returns, so the span's duration reflects only the measured
  call; it does not capture any additional in-flight time beyond that, and it
  does not measure the blocking wait itself.
* A `Receive` call that times out and returns `null` (no message available)
  produces no span.
* Browsing a queue via `IQueueBrowser` is not instrumented
  (`IBM.XMS.Client.Impl.XmsQueueBrowserImpl.GetEnumerator()`).
* Transacted session semantics are not modeled by this instrumentation:
  `IBM.XMS.Client.Impl.XmsSessionImpl.Commit()` and `.Rollback()` are not
  instrumented, nor is XA resource enlistment.
* .NET Framework is untested.
* The integration test requires the IBM MQ container image
  (`icr.io/ibm-messaging/mq`), which is not available for arm64, so the tests
  skip on arm64 runners.
* Consumer spans are created as separate trace roots, each carrying a
  single link to the producer span, rather than as children. This
  follows the semantic conventions, which use links as the default
  correlation mechanism, and matches this repository's Kafka and
  RabbitMqLegacy instrumentations. Because a consumer span is a trace
  root, its sampling decision is made independently of the producer's.

## Verified compatibility

The instrumented implementation type names and method signatures in
`amqmxmsstd` are the same in the `IBMXMSDotnetClient` package versions `9.1.4`,
`9.2.0`, `9.3.0`, `9.4.3` and `10.0.1`. The integration tests run against
`9.4.3` and `10.0.1`.
