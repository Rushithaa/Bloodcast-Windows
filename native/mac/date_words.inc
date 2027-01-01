// Writes how dates are written in `locale`, such as fr-FR, or by the user when it is empty: the lines that
// `date_words` reads. Returns their length, or 0 for a locale that macOS doesn't know.
uint64_t bloodcast_date_words(const uint8_t *locale, size_t len, uint8_t *out, size_t cap) {
    @autoreleasepool {
        NSDateFormatter *f = [NSDateFormatter new];
        if (len > 0) {
            NSString *name = [bloodcast_text_of(locale, len) stringByReplacingOccurrencesOfString:@"-" withString:@"_"];
            if (!name || ![NSLocale.availableLocaleIdentifiers containsObject:name]) return 0;
            f.locale = [NSLocale localeWithLocaleIdentifier:name];
        } else {
            f.locale = NSLocale.autoupdatingCurrentLocale;
        }
        // Years and months are counted as Blood does, also where macOS has another calendar, as in Iran and Saudi Arabia.
        f.calendar = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
        NSMutableArray<NSString *> *lines = [NSMutableArray array];
        for (NSArray<NSString *> *words in @[f.monthSymbols, f.shortMonthSymbols, f.weekdaySymbols, f.shortWeekdaySymbols, @[f.AMSymbol ?: @"", f.PMSymbol ?: @""]]) [lines addObject:[words componentsJoinedByString:@"\t"]];
        f.dateStyle = NSDateFormatterMediumStyle;
        f.timeStyle = NSDateFormatterNoStyle;
        [lines addObject:f.dateFormat];
        f.dateStyle = NSDateFormatterNoStyle;
        f.timeStyle = NSDateFormatterShortStyle;
        [lines addObject:f.dateFormat];
        f.dateStyle = NSDateFormatterMediumStyle;
        [lines addObject:f.dateFormat];
        [lines addObject:f.locale.decimalSeparator ?: @""];
        return bloodcast_put_text([lines componentsJoinedByString:@"\n"], out, cap);
    }
}
