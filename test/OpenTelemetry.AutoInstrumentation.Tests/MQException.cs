// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

// The instrumentation recognises IBM's exception by its full name, so the tests need a type with that name.
namespace IBM.WMQ;

#pragma warning disable CA1032 // Only the constructor the tests use is needed.
#pragma warning disable CA1064 // CA1515 wants test types internal.
internal sealed class MQException(string reasonCodeName) : Exception(reasonCodeName);
#pragma warning restore CA1064
#pragma warning restore CA1032
