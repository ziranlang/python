// Generated from the ZX01 image descriptor table.
export interface HashState {
  readonly name: string;
  readonly digest_size: number;
  readonly block_size: number;
  update: (arg0: Uint8Array) => void;
  digest: () => Uint8Array;
  hexdigest: () => string;
  copy: () => HashState;
}

export interface ShakeState {
  readonly name: string;
  readonly digest_size: number;
  readonly block_size: number;
  update: (arg0: Uint8Array) => void;
  digest: (arg0: number) => Uint8Array;
  hexdigest: (arg0: number) => string;
  copy: () => ShakeState;
}

export declare const _sha2: Record<string, any>;
export declare const _sha1: Record<string, any>;
export declare const _md5: Record<string, any>;
export declare const _hashlib: Record<string, any>;

export declare function sha512(arg0?: Uint8Array): HashState;

export declare function sha384(arg0?: Uint8Array): HashState;

export declare function sha256(arg0?: Uint8Array): HashState;

export declare function sha224(arg0?: Uint8Array): HashState;

export declare function sha1(arg0?: Uint8Array): HashState;

export declare function md5(arg0?: Uint8Array): HashState;

export declare const algorithms_guaranteed: Set<string>;
export declare const algorithms_available: Set<string>;

export declare function file_digest(
  arg0: any,
  arg1: string | (() => HashState)
): HashState;

export declare function create(arg0: string, arg1?: Uint8Array): HashState;

export declare function shake_256(arg0?: Uint8Array): ShakeState;

export declare function shake_128(arg0?: Uint8Array): ShakeState;

export declare function sha3_512(arg0?: Uint8Array): HashState;

export declare function sha3_384(arg0?: Uint8Array): HashState;

export declare function sha3_256(arg0?: Uint8Array): HashState;

export declare function sha3_224(arg0?: Uint8Array): HashState;

export declare function blake2s(arg0?: Uint8Array): HashState;

export declare function blake2b(arg0?: Uint8Array): HashState;
