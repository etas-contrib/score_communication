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

Gateway IPC Binding Unit Class Design
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

The ``gateway_ipc_binding_mw_com`` unit bridges SOCom services across processes over ``score::mw::com``.
``GatewayIpcBindingClient`` and ``GatewayIpcBindingServer`` expose the client and server endpoints,
``SomeipdServiceProvider`` and ``SomeipdServiceConsumer`` exchange ``ServiceConfiguration`` and ``BridgedEventSize``
control data in ``FixedSizeContainer`` buffers, and ``ConsumerServiceBinding`` and ``ProviderServiceBinding``
implement ``ServiceBinding`` for per-service event transport. Configuration structures live in ``EventConfig`` and
``ServiceConfig`` with ``Role`` and ``MwComEventId``, and failures are reported via ``MwComBindingError``.

.. uml:: gateway_ipc_binding_class_diagram.puml
   :align: center
   :alt: Gateway IPC Binding Class Diagram
   :width: 100%
