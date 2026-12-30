// Error helpers for the expression parser and evaluator.

export function syntaxError(message, position) {
    const error = new SyntaxError(message);
    if (position !== undefined) error.position = position;
    return error;
}

export function limitError(name, value) {
    const error = new RangeError(`${name} limit exceeded (${value})`);
    error.limit = name;
    return error;
}
