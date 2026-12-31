"""CPython 3.13 name suggestions, scored on UTF-8 bytes."""


def _distance(a, b, limit):
    # The 40-byte bound applies only to the unmatched part of the two names.
    start = 0
    end_a, end_b = len(a), len(b)
    if abs(end_a - end_b) * 2 > limit:
        return limit + 1
    while start < end_a and start < end_b and a[start] == b[start]:
        start += 1
    while end_a > start and end_b > start and a[end_a - 1] == b[end_b - 1]:
        end_a -= 1
        end_b -= 1
    if start == end_a or start == end_b:
        return 2 * abs(end_a - end_b)
    if max(end_a, end_b) - start > 40:
        return limit + 1
    left, right = a[start:end_a], b[start:end_b]
    if len(left) > len(right):
        left, right = right, left
    row = [2 * i for i in range(len(left) + 1)]
    for i, ch in enumerate(right, 1):
        diagonal = row[0]
        row[0] = i * 2
        for j, other in enumerate(left, 1):
            cost = 2
            if ch == other:
                cost = 0
            elif ch ^ other == 32 and 65 <= min(ch, other) <= 90:
                cost = 1
            previous = row[j]
            row[j] = min(diagonal + cost, row[j - 1] + 2, previous + 2)
            diagonal = previous
        if min(row) > limit:
            return limit + 1
    return row[-1]


def _generate_suggestions(candidates, item, /):
    if not isinstance(item, str):
        raise TypeError('_generate_suggestions() argument 2 must be str, not ' + type(item).__name__)
    if type(candidates) is not list:
        raise TypeError('candidates must be a list')
    for candidate in candidates:
        if not isinstance(candidate, str):
            raise TypeError("all elements in 'candidates' must be strings")
    if len(candidates) >= 750:
        return None
    target = item.encode('utf-8')
    best = None
    for candidate in candidates:
        # Ties keep the first name. The current winner has already been encoded
        # and scored, so repeated references cannot improve the result.
        if candidate is best or item == candidate:
            continue
        name = candidate.encode('utf-8')
        # Distinct names cost at least one edit. Still encode every new name
        # because a later lone surrogate must raise even after a close match.
        if best is not None and score == 1:
            continue
        limit = (len(name) + len(target) + 3) // 3
        if best is not None:
            limit = min(limit, score - 1)
        distance = _distance(name, target, limit)
        if distance <= limit:
            best, score = candidate, distance
    return best
