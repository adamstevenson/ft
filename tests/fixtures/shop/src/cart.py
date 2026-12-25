TAX_RATE = 0.19


def total(prices):
    return sum(prices) * (1 + TAX_RATE)


def discount(prices, percent):
    return total(prices) * (1 - percent / 100)
