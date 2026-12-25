// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// This file is part of dev/bots/test.dart's runEmbeddingTreeShakingTests test.

import 'package:flutter/material.dart';

void main() {
  // This string is searched for verbatim by dev/bots/test.dart:
  runApp(
    const MaterialApp(
      title: 'TEXT FIELD TEST APP',
      home: Material(child: TextField()),
    ),
  );
}
