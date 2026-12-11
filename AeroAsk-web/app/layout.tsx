// app/layout.tsx

import type { Metadata } from 'next';
import type { Viewport } from 'next';
import SmoothScrollProvider from '@/components/SmoothScrollProvider';
import WorldMapBackground from './(home)/components/WorldMapBackground';
import './globals.css';

export const metadata: Metadata = {
  title: 'AeroAsk',
  description: 'AeroAsk - a search engine for Aviation Stack Exchange questions and answers',
};

export const viewport: Viewport = {
  width: 'device-width',
  initialScale: 1,
  maximumScale: 5,
  themeColor: '#050b1a',
};

export default function RootLayout({
  children,
}: {
  children: React.ReactNode;
}) {
  return (
    <html lang="en">
      <body>
        <WorldMapBackground />
        <SmoothScrollProvider>{children}</SmoothScrollProvider>
      </body>
    </html>
  );
}