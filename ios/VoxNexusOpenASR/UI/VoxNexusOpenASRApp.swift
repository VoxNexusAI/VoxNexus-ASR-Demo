// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

import SwiftUI

@main
struct VoxNexusOpenASRApp: App {
    @StateObject private var viewModel = AppViewModel()

    var body: some Scene {
        WindowGroup("VoxNexus OpenASR") {
            ContentView()
                .environmentObject(viewModel)
        }
        #if os(macOS)
        .defaultSize(width: 940, height: 700)
        #endif
    }
}
