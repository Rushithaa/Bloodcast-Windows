// The panels in which the user chooses something for the settings. A part of settings_mac.m.

// Lets the user choose an app, and tells its name as the event `skipped`.
void bloodcast_form_choose_app(void) {
    if (!g_settings) return;
    NSOpenPanel *p = [NSOpenPanel openPanel];
    p.allowedContentTypes = @[UTTypeApplicationBundle];
    p.directoryURL = [NSURL fileURLWithPath:@"/Applications"];
    p.prompt = W(@"Add");
    p.message = W(@"Choose an app whose copies Bloodcast should never keep.");
    [p beginSheetModalForWindow:g_settings.window completionHandler:^(NSModalResponse r) {
        NSString *path = r == NSModalResponseOK ? p.URL.path : nil;
        NSString *name = path ? [NSFileManager.defaultManager displayNameAtPath:path] : @"";
        // Finder can be set to show the ending.
        if (path) tell(@"skipped", [name.pathExtension isEqualToString:@"app"] ? name.stringByDeletingPathExtension : name);
    }];
}

// The same for a folder whose files are never shown, as `leave_out`.
void bloodcast_form_choose_folder(void) {
    if (!g_settings) return;
    NSOpenPanel *p = [NSOpenPanel openPanel];
    p.canChooseFiles = NO;
    p.canChooseDirectories = YES;
    p.prompt = W(@"Add");
    [p beginSheetModalForWindow:g_settings.window completionHandler:^(NSModalResponse r) { if (r == NSModalResponseOK && p.URL.path) tell(@"leave_out", p.URL.path); }];
}

void bloodcast_form_choose_export(void) {
    if (!g_settings) return;
    NSOpenPanel *p = [NSOpenPanel openPanel];
    NSMutableArray<UTType *> *types = [NSMutableArray arrayWithObject:UTTypeJSON];
    for (NSString *end in @[@"rayconfig", @"tinycast"]) if ([UTType typeWithFilenameExtension:end]) [types addObject:[UTType typeWithFilenameExtension:end]];
    p.allowedContentTypes = types;
    p.prompt = W(@"Preview");
    p.message = W(@"You see what would change before anything does. The other launcher keeps everything.");
    [p beginSheetModalForWindow:g_settings.window completionHandler:^(NSModalResponse r) {
        if (r == NSModalResponseOK && p.URL.path) tell(@"import_file", p.URL.path);
    }];
}

// Asks for the passphrase of the export `name`, and tells it as `import_words`, or that the user would rather not.
void bloodcast_form_ask_words(const uint8_t *name, size_t len, uint64_t wrong) {
    if (!g_settings) return;
    NSAlert *a = [NSAlert new];
    a.messageText = bloodcast_text_of(name, len);
    a.informativeText = wrong ? W(@"That is not its passphrase. Try again") : W(@"The file is locked. Type the passphrase you chose when you exported it");
    NSSecureTextField *words = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, 0, 230, 24)];
    words.placeholderString = W(@"Passphrase");
    words.accessibilityLabel = W(@"Passphrase");
    a.accessoryView = words;
    [a addButtonWithTitle:W(@"Open")];
    [a addButtonWithTitle:W(@"Cancel")].keyEquivalent = @"\033";
    a.window.initialFirstResponder = words;
    [a beginSheetModalForWindow:g_settings.window completionHandler:^(NSModalResponse r) {
        if (r == NSAlertFirstButtonReturn) tell(@"import_words", words.stringValue); else tell(@"import_cancel", @"");
    }];
}
