// Checks how an event is written down for Bloodcast. The events are made up and saved nowhere, and no calendar is opened or
// asked for.
#import "../../native/mac/shared.h"
#import <EventKit/EventKit.h>

#define CHECK(ok, what) do { if (!(ok)) { printf("events: %s (line %d)\n", what, __LINE__); return 1; } } while (0)

NSString *bloodcast_event_line(EKEvent *e);
uint64_t bloodcast_events(uint8_t *out, size_t cap);
void bloodcast_events_drop(void);
void bloodcast_wake_loop(void) {}

int main(void) {
    @autoreleasepool {
        EKEventStore *store = [EKEventStore new];
        EKEvent *e = [EKEvent eventWithEventStore:store];
        e.title = @"Lunch\twith\nSam";
        e.location = @"Corner\r\nKitchen";
        e.notes = @"See\thttps://meet.google.com/abc-defg-hij\nBring cake";
        e.URL = [NSURL URLWithString:@"https://example.com/lunch"];
        e.startDate = [NSDate dateWithTimeIntervalSince1970:1798536900];
        e.endDate = [NSDate dateWithTimeIntervalSince1970:1798540500];
        NSArray<NSString *> *p = [bloodcast_event_line(e) componentsSeparatedByString:@"\t"];
        CHECK(p.count == 7, "a line has seven parts, whatever is written in them");
        CHECK([p[0] isEqual:@"1798536900"] && [p[1] isEqual:@"1798540500"] && [p[2] isEqual:@"0"], "it has its times");
        CHECK([p[4] isEqual:@"Lunch with Sam"], "its title is on one line");
        CHECK([p[5] hasPrefix:@"Corner"] && [p[5] hasSuffix:@"Kitchen"] && ![p[5] containsString:@"\n"], "and so is its place");
        CHECK([p[6] hasPrefix:@"https://example.com/lunch See https://meet.google.com/abc-defg-hij "] && [p[6] hasSuffix:@"cake\n"], "all else comes last");
        CHECK([p[3] hasPrefix:@"ical://ekevent/"] && [p[3] hasSuffix:@"?method=show&options=more"] && [NSURL URLWithString:p[3]], "Calendar can show it");
        CHECK(![p[3] containsString:@"T093500Z"], "one that comes once needs no day");
        [e addRecurrenceRule:[[EKRecurrenceRule alloc] initRecurrenceWithFrequency:EKRecurrenceFrequencyWeekly interval:1 end:nil]];
        CHECK([bloodcast_event_line(e) containsString:@"ical://ekevent/20261229T093500Z/"], "one that repeats says which day");
        e.allDay = YES;
        CHECK([[bloodcast_event_line(e) componentsSeparatedByString:@"\t"][2] isEqual:@"1"], "one for the whole day says so");
        e.notes = [@"" stringByPaddingToLength:100000 withString:@"👩‍👩‍👧" startingAtIndex:0];
        CHECK([bloodcast_event_line(e) lengthOfBytesUsingEncoding:NSUTF8StringEncoding] > 0 && bloodcast_event_line(e).length < 8000, "long notes are cut between two signs");
        CHECK(bloodcast_events(NULL, 0) == UINT64_MAX, "nothing was read");
        bloodcast_events_drop();
        CHECK(bloodcast_events(NULL, 0) == UINT64_MAX, "nor kept");
        puts("events ok");
    }
    return 0;
}
