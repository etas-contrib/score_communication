..
   # *******************************************************************************
   # Copyright (c) 2026 Contributors to the Eclipse Foundation
   #
   # See the NOTICE file(s) distributed with this work for additional
   # information regarding copyright ownership.
   #
   # This program and the accompanying materials are made available under the
   # terms of the Apache License Version 2.0 which is available at
   # https://www.apache.org/licenses/LICENSE-2.0
   #
   # SPDX-License-Identifier: Apache-2.0
   # *******************************************************************************

SOCom Unit Class Design
^^^^^^^^^^^^^^^^^^^^^^^

The ``socom`` unit provides the in-process service connector abstraction under ``score::socom``. ``RuntimeImpl``
implements ``Runtime`` to match ``ClientConnector`` instances with state-typed ``DisabledServerConnector`` and
``EnabledServerConnector`` instances using ``ServiceInterfaceIdentifier``, ``ServiceInstance``, and
``ServiceInterfaceDefinition`` / ``ServerServiceInterfaceDefinition``. Zero-copy byte buffers travel in ``Payload``
and ``WritablePayload``, method calls use ``MethodInvocation`` and ``MethodCallReplyData``, and errors are returned
through ``Error``, ``ServerConnectorError``, and ``ConstructionError``.

.. uml:: socom_class_diagram.puml
   :align: center
   :alt: SOCom Class Diagram
   :width: 100%
