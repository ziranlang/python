"""IMAP flags, tags and INTERNALDATE conversions for CPython 3.13.5 (PSF)."""

import calendar
from datetime import datetime, timedelta, timezone
import re
import time


Months = ' Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec'.split(' ')
Mon2num = {month.encode(): index for index, month in enumerate(Months) if index}
Flags = re.compile(br'.*FLAGS \((?P<flags>[^)]*)\)')
InternalDate = re.compile(
    br'.*INTERNALDATE "(?P<day>[ 0-3][0-9])-(?P<mon>[A-Z][a-z]{2})-(?P<year>[0-9]{4}) '
    br'(?P<hour>[0-9]{2}):(?P<min>[0-9]{2}):(?P<sec>[0-9]{2}) '
    br'(?P<zonen>[-+])(?P<zoneh>[0-9]{2})(?P<zonem>[0-9]{2})"')


def ParseFlags(resp):
    match = Flags.match(resp)
    if match is None:
        return ()
    return tuple(match.group('flags').split())


def Int2AP(num):
    number = int(abs(num))
    digits = bytearray()
    while number:
        number, digit = divmod(number, 16)
        digits.append(65 + digit)
    digits.reverse()
    return bytes(digits)


def Internaldate2tuple(resp):
    match = InternalDate.match(resp)
    if match is None:
        return None
    day, month, year, hour, minute, second, sign, hours, minutes = match.groups()
    offset = int(hours) * 3600 + int(minutes) * 60
    if sign == b'-':
        offset = -offset
    stamp = calendar.timegm((int(year), Mon2num[month], int(day), int(hour), int(minute), int(second)))
    return time.localtime(stamp - offset)


def _tuple_offset(value):
    if hasattr(value, 'tm_gmtoff'):
        return value.tm_gmtoff
    if not time.daylight:
        return -time.timezone
    dst = value[8]
    if dst == -1:
        dst = time.localtime(time.mktime(value))[8]
    return -(time.timezone, time.altzone)[dst]


def Time2Internaldate(date_time):
    if isinstance(date_time, (int, float)):
        date_time = time.localtime(date_time)
    if isinstance(date_time, tuple):
        zone = timezone(timedelta(seconds=_tuple_offset(date_time)))
        instant = datetime(*date_time[:6], tzinfo=zone)
    elif isinstance(date_time, datetime):
        if date_time.tzinfo is None:
            raise ValueError('date_time must be aware')
        instant = date_time
    elif isinstance(date_time, str) and date_time[0] == '"' and date_time[-1] == '"':
        return date_time
    else:
        raise ValueError('date_time not of a known type')
    # IMAP always spells months in English, regardless of the host locale.
    return instant.strftime('"%d-' + Months[instant.month] + '-%Y %H:%M:%S %z"')
