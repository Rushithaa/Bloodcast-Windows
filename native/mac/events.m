// The calendar, which Bloodcast only ever reads: what is in it for the next days, when somebody looks. Nothing of it is
// kept. EventKit is loaded then, and not with every start.
#import "shared.h"
#import <EventKit/EventKit.h>
#include <dlfcn.h>
#include <stdatomic.h>

// See events.blood.
#define STILL_READING UINT64_MAX
static const NSUInteger kMostEvents = 500, kMostWords = 6000;

// Every reading has a number. What an older one found is not wanted any more.
static _Atomic uint64_t g_reading;
// For the main thread alone.
static NSData *g_events;

static Class store_class(void) {
    static Class store;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        if (dlopen("/System/Library/Frameworks/EventKit.framework/EventKit", RTLD_LAZY)) store = NSClassFromString(@"EKEventStore");
    });
    return store;
}

// 0 when macOS was never asked, 1 when Bloodcast may read it, and 2 when it may not. Leave to add events is none to read them.
uint64_t bloodcast_events_right(void) {
    EKAuthorizationStatus status = store_class() ? [store_class() authorizationStatusForEntityType:EKEntityTypeEvent] : EKAuthorizationStatusDenied;
    return status == EKAuthorizationStatusFullAccess ? 1 : status == EKAuthorizationStatusNotDetermined ? 0 : 2;
}

// Has macOS ask the user. Once they have answered it asks no more, and its page in System Settings opens instead.
void bloodcast_events_ask(void) {
    if (bloodcast_events_right() == 0) {
        EKEventStore *store = [store_class() new];
        [store requestFullAccessToEventsWithCompletion:^(BOOL granted, NSError *error) {
            (void)granted, (void)error;
            // The store has to live until then.
            dispatch_async(dispatch_get_main_queue(), ^{ (void)store; bloodcast_wake_loop(); });
        }];
        return;
    }
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Calendars"]];
}

// On one line, and without what sets the parts of a line apart.
static NSString *plain(NSString *text) {
    if (text.length > kMostWords) text = [text substringToIndex:[text rangeOfComposedCharacterSequenceAtIndex:kMostWords].location];
    return [[text ?: @"" componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
}
static NSString *part(NSString *text) { return [plain(text) stringByReplacingOccurrencesOfString:@"\t" withString:@" "]; }

// What opens an event in Calendar. One that repeats needs its day too.
static NSString *link_to(EKEvent *e) {
    NSString *name = [e.calendarItemIdentifier stringByAddingPercentEncodingWithAllowedCharacters:NSCharacterSet.URLPathAllowedCharacterSet], *day = @"";
    if (e.hasRecurrenceRules) {
        NSDateFormatter *f = [NSDateFormatter new];
        f.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
        f.calendar = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
        // What takes all day is on that day everywhere.
        if (!e.allDay) f.timeZone = [NSTimeZone timeZoneForSecondsFromGMT:0];
        f.dateFormat = @"yyyyMMdd'T'HHmmss'Z/'";
        day = [f stringFromDate:e.startDate] ?: @"";
    }
    return [NSString stringWithFormat:@"ical://ekevent/%@%@?method=show&options=more", day, name];
}

static bool declined(EKEvent *e) {
    for (EKParticipant *who in e.attendees) if (who.isCurrentUser) return who.participantStatus == EKParticipantStatusDeclined;
    return false;
}

// Its line, see `read_events`.
NSString *bloodcast_event_line(EKEvent *e) {
    if (!e.startDate || !e.endDate || e.status == EKEventStatusCanceled || declined(e)) return @"";
    NSString *words = [NSString stringWithFormat:@"%@ %@", e.URL.absoluteString ?: @"", e.notes ?: @""];
    return [NSString stringWithFormat:@"%lld\t%lld\t%d\t%@\t%@\t%@\t%@\n", (long long)e.startDate.timeIntervalSince1970, (long long)e.endDate.timeIntervalSince1970,
        e.allDay, link_to(e), part(e.title), part(e.location), part(words)];
}

// Begins to read what is left of today and the days after it, `days` in all.
void bloodcast_events_read(uint64_t days) {
    uint64_t mine = ++g_reading;
    g_events = nil;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSMutableString *all = [NSMutableString new];
        @autoreleasepool {
            EKEventStore *store = [store_class() new];
            NSDate *now = NSDate.date;
            NSCalendar *ours = NSCalendar.currentCalendar;
            NSDate *end = [ours dateByAddingUnit:NSCalendarUnitDay value:(NSInteger)days toDate:[ours startOfDayForDate:now] options:0];
            NSArray<EKEvent *> *found = end ? [store eventsMatchingPredicate:[store predicateForEventsWithStartDate:now endDate:end calendars:nil]] : nil;
            found = [found sortedArrayUsingSelector:@selector(compareStartDateWithEvent:)];
            for (EKEvent *e in found.count > kMostEvents ? [found subarrayWithRange:NSMakeRange(0, kMostEvents)] : found) [all appendString:bloodcast_event_line(e)];
        }
        NSData *told = [all dataUsingEncoding:NSUTF8StringEncoding allowLossyConversion:YES] ?: NSData.data;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (mine != g_reading) return;
            g_events = told;
            bloodcast_wake_loop();
        });
    });
}

// The lines, or their length when they do not fit, or STILL_READING.
uint64_t bloodcast_events(uint8_t *out, size_t cap) {
    if (!g_events) return STILL_READING;
    if (g_events.length <= cap) [g_events getBytes:out length:g_events.length];
    return g_events.length;
}

void bloodcast_events_drop(void) {
    g_reading++;
    g_events = nil;
}
