import "./style.css";

export const metadata = {
  title: "TrailSense Display Simulator",
  description: "Simulatore interattivo del display 80x160 di TrailSense"
};

export default function RootLayout({ children }) {
  return (
    <html lang="it">
      <body>{children}</body>
    </html>
  );
}
