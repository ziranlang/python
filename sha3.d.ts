// Generated from the ZX01 image descriptor table.
export interface Sha3Hash {
  readonly name: string;
  readonly digest_size: number;
  readonly block_size: number;
  update: (arg0: Uint8Array) => void;
  copy: () => Sha3Hash;
  digest: (arg0?: number) => Uint8Array;
  hexdigest: (arg0?: number) => string;
}

export declare function shake_256(arg0?: Uint8Array): Sha3Hash;

export declare function shake_128(arg0?: Uint8Array): Sha3Hash;

export declare function sha3_512(arg0?: Uint8Array): Sha3Hash;

export declare function sha3_384(arg0?: Uint8Array): Sha3Hash;

export declare function sha3_256(arg0?: Uint8Array): Sha3Hash;

export declare function sha3_224(arg0?: Uint8Array): Sha3Hash;
